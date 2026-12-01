#pragma once
#include "driver/i2c_master.h"
#include "lvgl.h"

// Bring up ILI9341, backlight, FT6336 touch and LVGL. Returns the LVGL display.
lv_display_t *display_init(i2c_master_bus_handle_t bus, bool invert, bool bgr, bool flip);
void display_set_backlight(int percent);  // 0-100
