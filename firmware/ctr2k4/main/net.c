#include "net.h"
#include "settings.h"
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"

static const char *TAG = "net";
static volatile bool connected;
static char ip[16];
static bool started;
static volatile bool scanning;
static volatile bool ui_scanning;     // a Settings scan is running: pause connection attempts
static SemaphoreHandle_t scan_mtx;    // one scan at a time (connect loop vs Settings)
static TaskHandle_t conn_task;
static char joined_bssid[18];

// Nodes that refused us are skipped for a while, so we fall back to the next strongest
#define BAD_MAX 4
#define BAD_MS  (3 * 60 * 1000)
#define BAD_STRIKES 2   // a node may refuse once right after we drop (it still holds our old session)
static struct { uint8_t bssid[6]; int64_t until; } bad[BAD_MAX];
static uint8_t trying[6];
static uint8_t strike_bssid[6];
static int strikes;
static bool trying_set, got_ip_since_try;
static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }
static bool is_bad(const uint8_t *b) {
    for (int i = 0; i < BAD_MAX; i++) if (bad[i].until > now_ms() && !memcmp(bad[i].bssid, b, 6)) return true;
    return false;
}
static void mark_bad(const uint8_t *b) {
    int slot = 0;
    for (int i = 0; i < BAD_MAX; i++) if (bad[i].until < bad[slot].until) slot = i;
    memcpy(bad[slot].bssid, b, 6); bad[slot].until = now_ms() + BAD_MS;
    ESP_LOGW(TAG, "skipping node %02x:%02x:%02x:%02x:%02x:%02x for 3 min (it refused us twice)", b[0], b[1], b[2], b[3], b[4], b[5]);
}

// Connection policy for mesh networks: before each connect, scan and pick the strongest node
// advertising our SSID, then lock to that node's BSSID. (The ESP32's built-in choice kept joining
// a -84 dBm node while a -53 dBm node was in range.) Roaming hints (11k/v) are off so the mesh
// can't steer us away; Settings > WiFi > "Rejoin strongest node" re-runs the choice.
static void kick(void) { if (conn_task) xTaskNotifyGive(conn_task); }

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        kick();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        wifi_event_sta_connected_t *c = data;
        snprintf(joined_bssid, sizeof joined_bssid, "%02x:%02x:%02x:%02x:%02x:%02x", c->bssid[0], c->bssid[1],
                 c->bssid[2], c->bssid[3], c->bssid[4], c->bssid[5]);
        ESP_LOGI(TAG, "joined node %s ch %d", joined_bssid, c->channel);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *d = data;
        ESP_LOGW(TAG, "left node %02x:%02x:%02x:%02x:%02x:%02x reason %d rssi %d", d->bssid[0], d->bssid[1], d->bssid[2],
                 d->bssid[3], d->bssid[4], d->bssid[5], d->reason, d->rssi);
        bool was_connected = connected;
        connected = false; ip[0] = 0;
        // Refused before we ever got an IP: auth/assoc failure on that node
        if (trying_set && !got_ip_since_try && !was_connected && !memcmp(d->bssid, trying, 6)) {
            if (memcmp(strike_bssid, trying, 6)) { memcpy(strike_bssid, trying, 6); strikes = 0; }
            if (++strikes >= BAD_STRIKES) { mark_bad(trying); strikes = 0; }
            trying_set = false;
        }
        if (!scanning) kick();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        snprintf(ip, sizeof ip, IPSTR, IP2STR(&e->ip_info.ip));
        connected = true;
        got_ip_since_try = true;
        strikes = 0;
        ESP_LOGI(TAG, "got IP %s", ip);
    }
}

static void set_config(const uint8_t *bssid, uint8_t channel) {
    wifi_config_t wc = {0};
    strlcpy((char *)wc.sta.ssid, g_settings.wifi_ssid, sizeof wc.sta.ssid);
    strlcpy((char *)wc.sta.password, g_settings.wifi_pass, sizeof wc.sta.password);
    wc.sta.threshold.authmode = g_settings.wifi_pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    if (bssid) { wc.sta.bssid_set = 1; memcpy(wc.sta.bssid, bssid, 6); wc.sta.channel = channel; }
    esp_wifi_set_config(WIFI_IF_STA, &wc);
}

// Scan and return the strongest node advertising our SSID that isn't being skipped.
// If every node is being skipped, forget the skip list rather than giving up.
static bool best_node_once(uint8_t bssid[6], uint8_t *channel, int *rssi, bool *seen_any);
static bool best_node(uint8_t bssid[6], uint8_t *channel, int *rssi) {
    bool seen = false;
    if (best_node_once(bssid, channel, rssi, &seen)) return true;
    if (seen) {
        ESP_LOGW(TAG, "every node refused us; waiting 10 s, then retrying all of them");
        memset(bad, 0, sizeof bad);
        for (int i = 0; i < 50 && !ui_scanning; i++) vTaskDelay(pdMS_TO_TICKS(200));
        if (ui_scanning) return false;
        return best_node_once(bssid, channel, rssi, &seen);
    }
    return false;
}
static bool best_node_once(uint8_t bssid[6], uint8_t *channel, int *rssi, bool *seen_any) {
    wifi_scan_config_t sc = { .ssid = (uint8_t *)g_settings.wifi_ssid };
    bool ok = false;
    xSemaphoreTake(scan_mtx, portMAX_DELAY);
    scanning = true;
    if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
        uint16_t n = 0; esp_wifi_scan_get_ap_num(&n);
        wifi_ap_record_t *r = calloc(n ? n : 1, sizeof *r);
        if (r && esp_wifi_scan_get_ap_records(&n, r) == ESP_OK) {
            for (int i = 0; i < n; i++) {
                if (strcmp((char *)r[i].ssid, g_settings.wifi_ssid)) continue;
                *seen_any = true;
                if (is_bad(r[i].bssid)) continue;
                if (!ok || r[i].rssi > *rssi) { memcpy(bssid, r[i].bssid, 6); *channel = r[i].primary; *rssi = r[i].rssi; ok = true; }
            }
        }
        free(r);
    }
    scanning = false;
    xSemaphoreGive(scan_mtx);
    return ok;
}

static void connect_task(void *arg) {
    int backoff = 3000;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        while (ui_scanning) vTaskDelay(pdMS_TO_TICKS(200));
        if (!g_settings.wifi_ssid[0] || connected) continue;
        uint8_t bssid[6], ch = 0; int rssi = 0;
        if (best_node(bssid, &ch, &rssi)) {
            ESP_LOGI(TAG, "strongest node %02x:%02x:%02x:%02x:%02x:%02x ch %d %d dBm",
                     bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5], ch, rssi);
            set_config(bssid, ch);
            memcpy(trying, bssid, 6); trying_set = true; got_ip_since_try = false;
            backoff = 3000;
        } else {
            set_config(NULL, 0);   // not seen in the scan: let the driver search
        }
        esp_wifi_connect();
        // If this attempt fails, the disconnect event kicks us again; space retries out
        vTaskDelay(pdMS_TO_TICKS(backoff));
        if (backoff < 8000) backoff *= 2;
    }
}

void net_init(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    if (!g_settings.wifi_ssid[0]) ESP_LOGW(TAG, "no SSID set; use Settings > WiFi");
    scan_mtx = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(connect_task, "wificonn", 4096, NULL, 5, &conn_task, 0);
    esp_wifi_set_ps(WIFI_PS_NONE);   // low latency matters more than power for CW
    esp_wifi_start();                // always started, so Settings can scan before an SSID is set
    started = true;
}

void net_reconnect(void) {
    // New credentials, or "rejoin strongest node": drop the link; the disconnect event re-runs the choice
    if (connected) esp_wifi_disconnect();
    else kick();
}

int net_scan(net_ap_t *out, int max) {
    ui_scanning = true;
    xSemaphoreTake(scan_mtx, portMAX_DELAY);
    scanning = true;
    // A join attempt in progress blocks scanning, so stop it first (only when not connected)
    if (!connected) { esp_wifi_disconnect(); vTaskDelay(pdMS_TO_TICKS(300)); }
    wifi_scan_config_t sc = { .show_hidden = false };
    int n = 0;
    esp_err_t e = ESP_FAIL;
    for (int tries = 0; tries < 5 && (e = esp_wifi_scan_start(&sc, true)) != ESP_OK; tries++) {
        esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(400));
    }
    if (e != ESP_OK) ESP_LOGW(TAG, "scan failed: %s", esp_err_to_name(e));
    if (e == ESP_OK) {
        uint16_t cnt = 0;
        esp_wifi_scan_get_ap_num(&cnt);
        wifi_ap_record_t *recs = calloc(cnt ? cnt : 1, sizeof *recs);
        uint16_t got = cnt;
        if (recs && esp_wifi_scan_get_ap_records(&got, recs) == ESP_OK) {
            for (int i = 0; i < got && n < max; i++) {
                if (!recs[i].ssid[0]) continue;
                bool dup = false;   // keep the strongest of repeated SSIDs (records are sorted by RSSI)
                for (int j = 0; j < n; j++) if (!strcmp(out[j].ssid, (char *)recs[i].ssid)) dup = true;
                if (dup) continue;
                strlcpy(out[n].ssid, (char *)recs[i].ssid, sizeof out[n].ssid);
                out[n].rssi = recs[i].rssi;
                out[n].open = recs[i].authmode == WIFI_AUTH_OPEN;
                n++;
            }
        }
        free(recs);
    }
    scanning = false;
    xSemaphoreGive(scan_mtx);
    ui_scanning = false;
    if (g_settings.wifi_ssid[0] && !connected) kick();
    return n;
}

net_status_t net_status(void) {
    net_status_t s = { .connected = connected, .rssi = 0 };
    strlcpy(s.ip, ip, sizeof s.ip);
    wifi_ap_record_t ap;
    if (connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        s.rssi = ap.rssi;
        s.channel = ap.primary;
        snprintf(s.bssid, sizeof s.bssid, "%02x:%02x:%02x:%02x:%02x:%02x",
                 ap.bssid[0], ap.bssid[1], ap.bssid[2], ap.bssid[3], ap.bssid[4], ap.bssid[5]);
    }
    return s;
}

int net_tcp_probe(const char *host, int port, int timeout_ms) {
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *res = NULL;
    char ps[8]; snprintf(ps, sizeof ps, "%d", port);
    if (getaddrinfo(host, ps, &hints, &res) != 0 || !res) return EHOSTUNREACH;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { freeaddrinfo(res); return errno; }
    struct timeval tv = { .tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000 };
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    int r = connect(s, res->ai_addr, res->ai_addrlen);
    int err = r == 0 ? 0 : errno;
    close(s);
    freeaddrinfo(res);
    return err;
}
