#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    char wifi_ssid[33];
    char wifi_pass[65];
    char k4_host[64];
    uint16_t k4_port;
    char k4_pass[64];
    uint8_t lcd_invert;
    uint8_t lcd_bgr;
    uint8_t backlight;     // 0-100
    uint8_t lcd_flip;      // 1 = flip vertically
    uint16_t cw_tone;      // sidetone Hz
    uint8_t cw_vol;        // sidetone volume 0-100
    uint8_t cw_reverse;    // swap paddles
    uint8_t cw_mode_b;     // 1 = iambic B, 0 = iambic A
    uint8_t cw_tx;         // 1 = paddle/key keys the K4
    uint8_t ptt_enable;    // 1 = pushbutton 2 / jack ring keys PTT (and stops being a mode button)
} settings_t;

// Saved WiFi networks. g_settings.wifi_ssid/pass is the preferred one (the last one chosen by hand).
#define KNOWN_MAX 8
typedef struct { char ssid[33]; char pass[65]; } known_net_t;

extern settings_t g_settings;
int  settings_known_snapshot(known_net_t out[KNOWN_MAX]);       // thread-safe copy; returns count
bool settings_known_lookup(const char *ssid, char pass[65]);   // true if saved
void settings_known_add(const char *ssid, const char *pass);   // save, and make it the preferred network
void settings_known_forget(const char *ssid);
void settings_load(void);
void settings_save(void);
