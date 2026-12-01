#include "ui.h"
#include "inputs.h"
#include <stdio.h>
#include "esp_lvgl_port.h"
#include "lvgl.h"

static lv_obj_t *lbl_wifi, *lbl_k4, *lbl_freq, *lbl_event;
static lv_obj_t *knob_name[4], *knob_val[4], *key_led[4];

#define COL_BG      lv_color_hex(0x0B0F14)
#define COL_PANEL   lv_color_hex(0x18202A)
#define COL_TEXT    lv_color_hex(0xE6EDF3)
#define COL_DIM     lv_color_hex(0x7D8590)
#define COL_ACCENT  lv_color_hex(0x3FB950)
#define COL_WARN    lv_color_hex(0xD29922)
#define COL_TX      lv_color_hex(0xF85149)

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t col, const char *txt) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, col, 0);
    lv_label_set_text(l, txt);
    return l;
}

static lv_obj_t *panel(lv_obj_t *parent, int x, int y, int w, int h) {
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_set_pos(p, x, y); lv_obj_set_size(p, w, h);
    lv_obj_set_style_bg_color(p, COL_PANEL, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(p, 6, 0);
    lv_obj_set_style_pad_all(p, 6, 0);
    lv_obj_set_scrollable(p, false);
    lv_obj_set_clickable(p, false);   // let touches reach the screen handler
    return p;
}

static void on_touch(lv_event_t *e) {
    lv_point_t pt; lv_indev_get_point(lv_indev_active(), &pt);
    char b[40]; snprintf(b, sizeof b, "Touch %d,%d", (int)pt.x, (int)pt.y);
    lv_label_set_text(lbl_event, b);
    printf("%s\n", b);
}

void ui_init(void) {
    lvgl_port_lock(0);
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_clickable(scr, true);
    lv_obj_add_event_cb(scr, on_touch, LV_EVENT_PRESSED, NULL);

    // Status bar
    lv_obj_t *t = label(scr, &lv_font_montserrat_14, COL_TEXT, "CTR2-K4");
    lv_obj_set_pos(t, 6, 4);
    lbl_wifi = label(scr, &lv_font_montserrat_14, COL_WARN, LV_SYMBOL_WIFI " --");
    lv_obj_align(lbl_wifi, LV_ALIGN_TOP_RIGHT, -6, 4);
    lbl_k4 = label(scr, &lv_font_montserrat_14, COL_DIM, "K4 --");
    lv_obj_align(lbl_k4, LV_ALIGN_TOP_MID, 10, 4);

    // VFO A
    lv_obj_t *v = panel(scr, 4, 26, 232, 70);
    label(v, &lv_font_montserrat_14, COL_DIM, "VFO A");
    lbl_freq = label(v, &lv_font_montserrat_40, COL_ACCENT, "14.074.00");
    lv_obj_align(lbl_freq, LV_ALIGN_BOTTOM_RIGHT, 0, 4);

    // Knobs A-D
    static const char *names[4] = {"A", "B", "C", "D"};
    for (int k = 0; k < 4; k++) {
        lv_obj_t *p = panel(scr, 4 + (k / 2) * 118, 102 + (k % 2) * 66, 114, 60);
        knob_name[k] = label(p, &lv_font_montserrat_14, COL_DIM, names[k]);
        knob_val[k] = label(p, &lv_font_montserrat_28, COL_TEXT, "--");
        lv_obj_align(knob_val[k], LV_ALIGN_BOTTOM_RIGHT, 0, 4);
    }

    // Key indicators
    static const char *keys[4] = {"DIT", "DAH", "KEY", "PTT"};
    for (int i = 0; i < 4; i++) {
        key_led[i] = label(scr, &lv_font_montserrat_14, COL_DIM, keys[i]);
        lv_obj_set_pos(key_led[i], 10 + i * 58, 240);
    }

    // Last event
    lv_obj_t *ev = panel(scr, 4, 262, 232, 54);
    label(ev, &lv_font_montserrat_14, COL_DIM, "Last input");
    lbl_event = label(ev, &lv_font_montserrat_20, COL_TEXT, "Ready");
    lv_obj_align(lbl_event, LV_ALIGN_BOTTOM_LEFT, 0, 2);
    lvgl_port_unlock();
}

void ui_set_freq(uint32_t hz) {
    char b[24];
    snprintf(b, sizeof b, "%lu.%03lu.%02lu", (unsigned long)(hz / 1000000), (unsigned long)(hz / 1000 % 1000),
             (unsigned long)(hz % 1000 / 10));
    lvgl_port_lock(0); lv_label_set_text(lbl_freq, b); lvgl_port_unlock();
}

void ui_set_knob(int k, const char *name, const char *value) {
    lvgl_port_lock(0);
    if (name) lv_label_set_text(knob_name[k], name);
    if (value) lv_label_set_text(knob_val[k], value);
    lvgl_port_unlock();
}

void ui_set_event(const char *text) {
    lvgl_port_lock(0); lv_label_set_text(lbl_event, text); lvgl_port_unlock();
}

void ui_set_net(bool wifi, int rssi, const char *k4) {
    char b[24];
    if (wifi) snprintf(b, sizeof b, LV_SYMBOL_WIFI " %d", rssi); else snprintf(b, sizeof b, LV_SYMBOL_WIFI " --");
    lvgl_port_lock(0);
    lv_label_set_text(lbl_wifi, b);
    lv_obj_set_style_text_color(lbl_wifi, wifi ? COL_ACCENT : COL_WARN, 0);
    lv_label_set_text(lbl_k4, k4);
    lvgl_port_unlock();
}

void ui_set_keys(uint8_t bits) {
    static uint8_t last = 0xFF;
    if (bits == last) return;
    last = bits;
    lvgl_port_lock(0);
    for (int i = 0; i < 4; i++)
        lv_obj_set_style_text_color(key_led[i], (bits >> i) & 1 ? COL_TX : COL_DIM, 0);
    lvgl_port_unlock();
}
