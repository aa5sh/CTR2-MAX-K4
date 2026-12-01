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
    uint8_t lcd_flip;      // 1 = rotate 180 degrees
} settings_t;

extern settings_t g_settings;
void settings_load(void);
void settings_save(void);
