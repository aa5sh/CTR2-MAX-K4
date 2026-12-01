#include "settings.h"
#include <string.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static known_net_t known[KNOWN_MAX];
static int n_known;
static SemaphoreHandle_t kmtx;

static void known_save_locked(void) {
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, "known", known, sizeof(known_net_t) * n_known);
    nvs_commit(h);
    nvs_close(h);
}

int settings_known_snapshot(known_net_t out[KNOWN_MAX]) {
    xSemaphoreTake(kmtx, portMAX_DELAY);
    int n = n_known;
    memcpy(out, known, sizeof(known_net_t) * n);
    xSemaphoreGive(kmtx);
    return n;
}

bool settings_known_lookup(const char *ssid, char pass[65]) {
    bool found = false;
    xSemaphoreTake(kmtx, portMAX_DELAY);
    for (int i = 0; i < n_known; i++)
        if (!strcmp(known[i].ssid, ssid)) { if (pass) strlcpy(pass, known[i].pass, 65); found = true; break; }
    xSemaphoreGive(kmtx);
    return found;
}

void settings_known_add(const char *ssid, const char *pass) {
    xSemaphoreTake(kmtx, portMAX_DELAY);
    int i;
    for (i = 0; i < n_known && strcmp(known[i].ssid, ssid); i++) {}
    if (i == n_known) { if (n_known < KNOWN_MAX) n_known++; i = n_known - 1; }   // new: drop the oldest if full
    memmove(&known[1], &known[0], sizeof(known_net_t) * i);                       // most recent first
    strlcpy(known[0].ssid, ssid, sizeof known[0].ssid);
    strlcpy(known[0].pass, pass ? pass : "", sizeof known[0].pass);
    known_save_locked();
    xSemaphoreGive(kmtx);
    strlcpy(g_settings.wifi_ssid, ssid, sizeof g_settings.wifi_ssid);
    strlcpy(g_settings.wifi_pass, pass ? pass : "", sizeof g_settings.wifi_pass);
    settings_save();
}

void settings_known_forget(const char *ssid) {
    xSemaphoreTake(kmtx, portMAX_DELAY);
    for (int i = 0; i < n_known; i++) if (!strcmp(known[i].ssid, ssid)) {
        memmove(&known[i], &known[i + 1], sizeof(known_net_t) * (n_known - i - 1));
        n_known--;
        break;
    }
    known_save_locked();
    xSemaphoreGive(kmtx);
    if (!strcmp(g_settings.wifi_ssid, ssid)) {   // forgot the preferred one: fall back to the next saved
        known_net_t k[KNOWN_MAX]; int n = settings_known_snapshot(k);
        strlcpy(g_settings.wifi_ssid, n ? k[0].ssid : "", sizeof g_settings.wifi_ssid);
        strlcpy(g_settings.wifi_pass, n ? k[0].pass : "", sizeof g_settings.wifi_pass);
        settings_save();
    }
}

settings_t g_settings;

static void get_str(nvs_handle_t h, const char *k, char *dst, size_t n) {
    size_t len = n;
    if (nvs_get_str(h, k, dst, &len) != ESP_OK) dst[0] = 0;
}
static uint8_t get_u8(nvs_handle_t h, const char *k, uint8_t def) {
    uint8_t v; return nvs_get_u8(h, k, &v) == ESP_OK ? v : def;
}

void settings_load(void) {
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase(); nvs_flash_init();
    }
    memset(&g_settings, 0, sizeof g_settings);
    g_settings.k4_port = 9200; g_settings.lcd_invert = 1; g_settings.lcd_bgr = 1; g_settings.backlight = 80; g_settings.lcd_flip = 1;
    g_settings.cw_tone = 600; g_settings.cw_vol = 50; g_settings.cw_mode_b = 1; g_settings.cw_tx = 1; g_settings.ptt_enable = 1;
    if (!kmtx) kmtx = xSemaphoreCreateMutex();
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READONLY, &h) != ESP_OK) return;
    size_t klen = sizeof known;
    if (nvs_get_blob(h, "known", known, &klen) == ESP_OK) n_known = klen / sizeof(known_net_t);
    get_str(h, "ssid", g_settings.wifi_ssid, sizeof g_settings.wifi_ssid);
    get_str(h, "wpass", g_settings.wifi_pass, sizeof g_settings.wifi_pass);
    get_str(h, "k4host", g_settings.k4_host, sizeof g_settings.k4_host);
    get_str(h, "k4pass", g_settings.k4_pass, sizeof g_settings.k4_pass);
    uint16_t p; if (nvs_get_u16(h, "k4port", &p) == ESP_OK) g_settings.k4_port = p;
    g_settings.lcd_invert = get_u8(h, "inv", 1);
    g_settings.lcd_bgr = get_u8(h, "bgr", 1);
    g_settings.backlight = get_u8(h, "bl", 80);
    g_settings.lcd_flip = get_u8(h, "flip", 1);
    uint16_t tone; if (nvs_get_u16(h, "cwtone", &tone) == ESP_OK) g_settings.cw_tone = tone;
    g_settings.cw_vol = get_u8(h, "cwvol", 50);
    g_settings.cw_reverse = get_u8(h, "cwrev", 0);
    g_settings.cw_mode_b = get_u8(h, "cwmodeb", 1);
    g_settings.ptt_enable = get_u8(h, "ptt", 1);
    g_settings.cw_tx = get_u8(h, "cwtx", 1);
    nvs_close(h);
    // First run with saved networks: carry the existing network over
    if (!n_known && g_settings.wifi_ssid[0]) {
        strlcpy(known[0].ssid, g_settings.wifi_ssid, sizeof known[0].ssid);
        strlcpy(known[0].pass, g_settings.wifi_pass, sizeof known[0].pass);
        n_known = 1;
        known_save_locked();
    }
}

void settings_save(void) {
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "ssid", g_settings.wifi_ssid);
    nvs_set_str(h, "wpass", g_settings.wifi_pass);
    nvs_set_str(h, "k4host", g_settings.k4_host);
    nvs_set_str(h, "k4pass", g_settings.k4_pass);
    nvs_set_u16(h, "k4port", g_settings.k4_port);
    nvs_set_u8(h, "inv", g_settings.lcd_invert);
    nvs_set_u8(h, "bgr", g_settings.lcd_bgr);
    nvs_set_u8(h, "bl", g_settings.backlight);
    nvs_set_u8(h, "flip", g_settings.lcd_flip);
    nvs_set_u16(h, "cwtone", g_settings.cw_tone);
    nvs_set_u8(h, "cwvol", g_settings.cw_vol);
    nvs_set_u8(h, "cwrev", g_settings.cw_reverse);
    nvs_set_u8(h, "cwmodeb", g_settings.cw_mode_b);
    nvs_set_u8(h, "ptt", g_settings.ptt_enable);
    nvs_set_u8(h, "cwtx", g_settings.cw_tx);
    nvs_commit(h);
    nvs_close(h);
}
