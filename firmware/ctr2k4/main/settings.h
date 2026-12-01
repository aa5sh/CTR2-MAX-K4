#pragma once
#include <stdint.h>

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

extern settings_t g_settings;
void settings_load(void);
void settings_save(void);
