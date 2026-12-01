#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "radio.h"
#include "lvgl.h"

void ui_init(void);
// Redraw the main screen from a radio snapshot (skipped while settings are open)
void ui_render(const radio_t *r, uint32_t vfo_a_display, int step_hz, bool wifi, int rssi, bool cw_tx);
void ui_set_event(const char *text);
void ui_set_keys(uint8_t keybits);
// These take the LVGL lock themselves; safe to call from any task.
void ui_popup(const char *title, const char *value);
void ui_open_settings(void);
void ui_open_mode_menu(void);
void ui_open_band_menu(void);
// For settings_ui.c (called with the lock held)
lv_obj_t *ui_main_screen(void);
