// K4 remote-server client for port 9205.
//   connect -> send SHA-384(password) hex, unframed -> first framed packet = logged in
//   -> RDY; (state dump) K41; ER1; -> seed queries and auto-reports -> PING; every second
// A wrong password shows up as the radio closing the socket within a few seconds without
// sending anything.
#include "k4link.h"
#include "k4proto.h"
#include "radio.h"
#include "net.h"
#include "settings.h"
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"

static const char *TAG = "k4link";

#define CMD_MAX         64
#define PING_MS         1000
#define PING_MISS_MAX   6
#define PASSWORD_MS     3000
#define AUTH_TIMEOUT_MS 6000

typedef struct { char s[CMD_MAX]; } cmd_t;
static QueueHandle_t txq;
static volatile bool restart_req;
static volatile bool link_up;
static unsigned n_cat, n_audio, n_pan, rtt_ms;
static int64_t ping_sent_us;

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

void k4link_stats(unsigned *c, unsigned *a, unsigned *p, unsigned *r) { *c = n_cat; *a = n_audio; *p = n_pan; *r = rtt_ms; }
void k4link_restart(void) { restart_req = true; }

bool k4link_send(const char *cmd) {
    if (!link_up || !txq) return false;
    cmd_t c; strlcpy(c.s, cmd, sizeof c.s);
    return xQueueSend(txq, &c, 0) == pdTRUE;
}

static bool send_all(int fd, const void *buf, size_t n) {
    const uint8_t *p = buf;
    while (n) {
        int w = send(fd, p, n, 0);
        if (w < 0) { if (errno == EAGAIN || errno == EWOULDBLOCK) { vTaskDelay(1); continue; } return false; }
        p += w; n -= w;
    }
    return true;
}

static bool raw_mode;   // plain CAT (e.g. port 9200): no login, no framing

static bool send_cat(int fd, const char *cmd) {
    if (raw_mode) return send_all(fd, cmd, strlen(cmd));
    uint8_t f[CMD_MAX + 16];
    size_t n = k4_frame_cat(f, sizeof f, cmd);
    if (!n) return false;
    if (strncmp(cmd, "PING", 4) && strncmp(cmd, "ID;", 3)) ESP_LOGD(TAG, "> %s", cmd);
    return send_all(fd, f, n);
}

typedef struct { bool got_any, pong; char cmd[256]; size_t k; } rx_ctx_t;

// Feed CAT text. Responses are ';'-terminated and may span reads.
static void on_text(rx_ctx_t *ctx, const uint8_t *p, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char ch = p[i];
        if (ch == ';') {
            ctx->cmd[ctx->k] = 0;
            if (ctx->k) {
                const char *cmd = ctx->cmd;
                // Keepalive answers: PONG on the remote protocol, ID on plain CAT
                if (!strncmp(cmd, "PONG", 4) || !strncmp(cmd, "ID", 2)) {
                    ctx->pong = true;
                    if (ping_sent_us) rtt_ms = (esp_timer_get_time() - ping_sent_us) / 1000;
                } else {
                    if (strncmp(cmd, "SM", 2) && strncmp(cmd, "TM", 2)) ESP_LOGD(TAG, "< %s", cmd);
                    radio_apply(cmd);
                }
            }
            ctx->k = 0;
        } else if (ctx->k < sizeof ctx->cmd - 1 && ch >= 0x20) {
            ctx->cmd[ctx->k++] = ch;
        }
    }
}

static void on_payload(const uint8_t *p, size_t len, void *vctx) {
    rx_ctx_t *ctx = vctx;
    ctx->got_any = true;
    if (!len) return;
    if (p[0] == K4_PT_AUDIO) { n_audio++; return; }
    if (p[0] == K4_PT_PAN || p[0] == K4_PT_MINIPAN) { n_pan++; return; }
    if (p[0] != K4_PT_CAT || len <= 3) return;
    n_cat++;
    ctx->k = 0;
    on_text(ctx, p + 3, len - 3);
}

// Seed queries after the RDY dump, plus auto-report enables
static const char *SEED[] = {
    "IF;", "FA;", "FB;", "MD;", "MD$;", "BW;", "BW$;", "IS;", "AG;", "AG$;", "RG;", "RG$;",
    "PC;", "KS;", "CW;", "KP;", "CP;", "MG;", "FT;", "SB;", "BN;", "VT;", "GT;", "NB;", "NR;", "NA;", "RT;", "XT;", "RO;",
    "SMH1;", "TM1;", "SMH;", "SMH$;",
};

static void session(void) {
    radio_set_link(LINK_CONNECTING, "Connecting");
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *res = NULL;
    char port[8]; snprintf(port, sizeof port, "%u", g_settings.k4_port);
    n_cat = n_audio = n_pan = 0;
    if (getaddrinfo(g_settings.k4_host, port, &hints, &res) != 0 || !res) {
        radio_set_link(LINK_LOST, "Bad address");
        vTaskDelay(pdMS_TO_TICKS(5000));
        return;
    }
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    struct timeval tv = { .tv_sec = 3 };
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    ESP_LOGI(TAG, "connecting %s:%s", g_settings.k4_host, port);
    if (connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
        freeaddrinfo(res); close(fd);
        radio_set_link(LINK_LOST, "No answer");
        vTaskDelay(pdMS_TO_TICKS(3000));
        return;
    }
    freeaddrinfo(res);

    raw_mode = g_settings.k4_port != 9205;
    if (!raw_mode) {
        char hex[K4_AUTH_HEX_LEN + 1];
        if (!k4_auth_hex(g_settings.k4_pass, hex) || !send_all(fd, hex, K4_AUTH_HEX_LEN)) {
            close(fd); radio_set_link(LINK_LOST, "Auth send failed"); vTaskDelay(pdMS_TO_TICKS(3000)); return;
        }
    }
    radio_set_link(LINK_AUTH, raw_mode ? "Opening CAT" : "Logging in");
    int64_t t0 = now_ms();

    static k4_decoder_t dec;
    if (!dec.buf) k4_decoder_init(&dec, 64 * 1024);
    k4_decoder_reset(&dec);
    rx_ctx_t ctx = {0};
    // Send the init right away: the radio answers it, and that answer proves the login
    if (raw_mode) { send_cat(fd, "K41;"); send_cat(fd, "AI4;"); send_cat(fd, "ID;"); }
    else { send_cat(fd, "RDY;"); send_cat(fd, "K41;"); send_cat(fd, "ER1;"); }
    bool seeded = false;
    int64_t t_ping = now_ms(), t_poll = now_ms();
    int missed = 0;
    xQueueReset(txq);

    static uint8_t rbuf[4096];
    while (!restart_req) {
        fd_set rs; FD_ZERO(&rs); FD_SET(fd, &rs);
        struct timeval to = { .tv_sec = 0, .tv_usec = 5000 };
        int r = select(fd + 1, &rs, NULL, NULL, &to);
        if (r > 0) {
            int n = recv(fd, rbuf, sizeof rbuf, 0);
            if (n <= 0) {
                bool pw = !ctx.got_any && now_ms() - t0 < PASSWORD_MS + 2000;
                ESP_LOGW(TAG, "closed by radio (%s)", pw ? "password?" : "link lost");
                radio_set_link(pw ? LINK_BAD_PASSWORD : LINK_LOST, pw ? "Password?" : "Link lost");
                break;
            }
            if (raw_mode) { ctx.got_any = true; n_cat++; on_text(&ctx, rbuf, n); }
            else k4_decoder_push(&dec, rbuf, n, on_payload, &ctx);
        }
        int64_t t = now_ms();
        if (!seeded && ctx.got_any) {
            seeded = true;
            link_up = true;
            radio_set_link(LINK_UP, "K4");
            ESP_LOGI(TAG, "logged in");
            for (size_t i = 0; i < sizeof SEED / sizeof SEED[0]; i++) send_cat(fd, SEED[i]);
        }
        if (!seeded && t - t0 > AUTH_TIMEOUT_MS) {
            radio_set_link(LINK_BAD_PASSWORD, "No reply");
            break;
        }
        // Outgoing commands
        cmd_t c;
        while (seeded && xQueueReceive(txq, &c, 0) == pdTRUE) {
            if (!send_cat(fd, c.s)) goto out;
        }
        // Keepalive
        if (t - t_ping >= PING_MS) {
            t_ping = t;
            if (ctx.pong) { missed = 0; ctx.pong = false; } else if (seeded) missed++;
            if (missed >= PING_MISS_MAX) { radio_set_link(LINK_LOST, "No PONG"); break; }
            ping_sent_us = esp_timer_get_time();
            if (!send_cat(fd, raw_mode ? "ID;" : "PING;")) break;
        }
        // Slow safety poll for things that may not auto-report
        if (seeded && t - t_poll >= 2000) {
            t_poll = t;
            send_cat(fd, "SB;"); send_cat(fd, "FT;"); send_cat(fd, "PC;");
        }
    }
out:
    link_up = false;
    shutdown(fd, SHUT_RDWR);
    close(fd);
    if (restart_req) { restart_req = false; radio_set_link(LINK_CONNECTING, "Reconnecting"); }
    else vTaskDelay(pdMS_TO_TICKS(2000));
}

static void link_task(void *arg) {
    for (;;) {
        if (!g_settings.k4_host[0] || (g_settings.k4_port == 9205 && !g_settings.k4_pass[0])) {
            radio_set_link(LINK_OFF, "K4 not set");
            restart_req = false;
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (!net_status().connected) {
            radio_set_link(LINK_NO_WIFI, "No WiFi");
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        session();
    }
}

void k4link_start(void) {
    txq = xQueueCreate(64, sizeof(cmd_t));
    xTaskCreatePinnedToCore(link_task, "k4link", 8192, NULL, 8, NULL, 0);
}
