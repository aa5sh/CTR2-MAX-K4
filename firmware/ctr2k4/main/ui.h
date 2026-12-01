#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "radio.h"

void ui_init(void);
// Redraw from a radio snapshot. Only labels whose text changed are touched.
void ui_render(const radio_t *r, uint32_t vfo_a_display, int step_hz, bool wifi, int rssi, bool cw_tx);
void ui_set_event(const char *text);
void ui_set_keys(uint8_t keybits);
