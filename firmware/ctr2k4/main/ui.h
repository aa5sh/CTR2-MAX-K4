#pragma once
#include <stdint.h>
#include <stdbool.h>

void ui_init(void);
// Every ui_* call takes the LVGL lock itself.
void ui_set_freq(uint32_t hz);
void ui_set_knob(int k, const char *name, const char *value);   // k = 0..3 (A-D)
void ui_set_event(const char *text);
void ui_set_net(bool wifi, int rssi, const char *k4);
void ui_set_keys(uint8_t keybits);
