#include "net.h"
#include "settings.h"
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"

static const char *TAG = "net";
static volatile bool connected;
static char ip[16];
static bool started;
static volatile bool scanning;

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (g_settings.wifi_ssid[0]) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        connected = false; ip[0] = 0;
        if (g_settings.wifi_ssid[0] && !scanning) esp_wifi_connect();   // keep retrying
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        snprintf(ip, sizeof ip, IPSTR, IP2STR(&e->ip_info.ip));
        connected = true;
        ESP_LOGI(TAG, "got IP %s", ip);
    }
}

static void apply_config(void) {
    wifi_config_t wc = {0};
    strlcpy((char *)wc.sta.ssid, g_settings.wifi_ssid, sizeof wc.sta.ssid);
    strlcpy((char *)wc.sta.password, g_settings.wifi_pass, sizeof wc.sta.password);
    wc.sta.threshold.authmode = g_settings.wifi_pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    esp_wifi_set_config(WIFI_IF_STA, &wc);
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
    // Always start the radio so Settings can scan, even before an SSID is set
    if (g_settings.wifi_ssid[0]) apply_config();
    else ESP_LOGW(TAG, "no SSID set; use Settings > WiFi");
    esp_wifi_set_ps(WIFI_PS_NONE);   // low latency matters more than power for CW
    esp_wifi_start();
    started = true;
}

void net_reconnect(void) {
    apply_config();
    if (!started) { esp_wifi_set_ps(WIFI_PS_NONE); esp_wifi_start(); started = true; return; }
    if (connected) esp_wifi_disconnect();   // the disconnect handler reconnects with the new config
    else esp_wifi_connect();
}

int net_scan(net_ap_t *out, int max) {
    scanning = true;
    wifi_scan_config_t sc = { .show_hidden = false };
    int n = 0;
    if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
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
    if (g_settings.wifi_ssid[0] && !connected) esp_wifi_connect();
    return n;
}

net_status_t net_status(void) {
    net_status_t s = { .connected = connected, .rssi = 0 };
    strlcpy(s.ip, ip, sizeof s.ip);
    wifi_ap_record_t ap;
    if (connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) s.rssi = ap.rssi;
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
