#include "ui.h"
#include "controls.h"
#include <stdio.h>
#include <string.h>
#include "esp_lvgl_port.h"
#include "lvgl.h"

#define COL_BG      lv_color_hex(0x0B0F14)
#define COL_PANEL   lv_color_hex(0x18202A)
#define COL_TEXT    lv_color_hex(0xE6EDF3)
#define COL_DIM     lv_color_hex(0x7D8590)
#define COL_ACCENT  lv_color_hex(0x3FB950)
#define COL_WARN    lv_color_hex(0xD29922)
#define COL_TX      lv_color_hex(0xF85149)
#define COL_INFO    lv_color_hex(0x58A6FF)

static lv_obj_t *lbl_cw, *lbl_wifi, *lbl_link, *lbl_freq, *lbl_mode, *lbl_band, *lbl_step, *lbl_vfob, *lbl_flags;
static lv_obj_t *bar_s, *lbl_s, *bar_sub, *lbl_event;
static lv_obj_t *knob_name[4], *knob_val[4], *key_led[4];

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
    lv_obj_set_style_pad_all(p, 5, 0);
    lv_obj_set_scrollable(p, false);
    lv_obj_set_clickable(p, false);
    return p;
}

static lv_obj_t *meter_bar(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t col) {
    lv_obj_t *b = lv_bar_create(parent);
    lv_obj_set_pos(b, x, y); lv_obj_set_size(b, w, h);
    lv_bar_set_range(b, 0, 1000);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x2D333B), LV_PART_MAIN);
    lv_obj_set_style_bg_color(b, col, LV_PART_INDICATOR);
    lv_obj_set_style_radius(b, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(b, 2, LV_PART_INDICATOR);
    lv_obj_set_style_anim_duration(b, 0, 0);
    lv_obj_set_clickable(b, false);
    return b;
}

static void on_touch(lv_event_t *e) {
    lv_point_t pt; lv_indev_get_point(lv_indev_active(), &pt);
    char b[40]; snprintf(b, sizeof b, "Touch %d,%d", (int)pt.x, (int)pt.y);
    lv_label_set_text(lbl_event, b);
}

void ui_init(void) {
    lvgl_port_lock(0);
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_clickable(scr, true);
    lv_obj_add_event_cb(scr, on_touch, LV_EVENT_PRESSED, NULL);

    // Status bar
    lbl_link = label(scr, &lv_font_montserrat_14, COL_WARN, "K4 --");
    lv_obj_set_pos(lbl_link, 6, 3);
    lbl_cw = label(scr, &lv_font_montserrat_14, COL_DIM, "CW TX off");
    lv_obj_align(lbl_cw, LV_ALIGN_TOP_MID, 14, 3);
    lbl_wifi = label(scr, &lv_font_montserrat_14, COL_WARN, LV_SYMBOL_WIFI " --");
    lv_obj_align(lbl_wifi, LV_ALIGN_TOP_RIGHT, -6, 3);

    // VFO panel
    lv_obj_t *v = panel(scr, 4, 22, 232, 86);
    lbl_mode = label(v, &lv_font_montserrat_14, COL_INFO, "---");
    lv_obj_set_pos(lbl_mode, 0, 0);
    lbl_band = label(v, &lv_font_montserrat_14, COL_DIM, "");
    lv_obj_set_pos(lbl_band, 60, 0);
    lbl_flags = label(v, &lv_font_montserrat_14, COL_WARN, "");
    lv_obj_align(lbl_flags, LV_ALIGN_TOP_RIGHT, 0, 0);
    lbl_freq = label(v, &lv_font_montserrat_40, COL_ACCENT, "--.---.--");
    lv_obj_align(lbl_freq, LV_ALIGN_RIGHT_MID, 0, 2);
    lbl_vfob = label(v, &lv_font_montserrat_14, COL_DIM, "B --");
    lv_obj_align(lbl_vfob, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lbl_step = label(v, &lv_font_montserrat_14, COL_DIM, "");
    lv_obj_align(lbl_step, LV_ALIGN_BOTTOM_RIGHT, 0, 0);

    // S-meter (main) with a thin sub bar under it
    lbl_s = label(scr, &lv_font_montserrat_14, COL_TEXT, "S --");
    lv_obj_set_pos(lbl_s, 6, 113);
    bar_s = meter_bar(scr, 70, 115, 164, 12, COL_ACCENT);
    bar_sub = meter_bar(scr, 70, 129, 164, 4, COL_INFO);
    lv_obj_set_hidden(bar_sub, true);

    // Knob panels laid out like the hardware: A over B on the left, C over D on the right
    for (int k = 0; k < 4; k++) {
        lv_obj_t *p = panel(scr, 4 + (k / 2) * 118, 138 + (k % 2) * 60, 114, 56);
        knob_name[k] = label(p, &lv_font_montserrat_14, COL_DIM, "");
        knob_val[k] = label(p, &lv_font_montserrat_28, COL_TEXT, "--");
        lv_obj_align(knob_val[k], LV_ALIGN_BOTTOM_RIGHT, 0, 4);
    }

    static const char *keys[4] = {"DIT", "DAH", "KEY", "PTT"};
    for (int i = 0; i < 4; i++) {
        key_led[i] = label(scr, &lv_font_montserrat_14, COL_DIM, keys[i]);
        lv_obj_set_pos(key_led[i], 10 + i * 58, 260);
    }

    lv_obj_t *ev = panel(scr, 4, 280, 232, 36);
    lbl_event = label(ev, &lv_font_montserrat_14, COL_TEXT, "Ready");
    lv_obj_align(lbl_event, LV_ALIGN_LEFT_MID, 0, 0);
    lvgl_port_unlock();
}

// Set a label's text only when it changed, so idle redraws are skipped
static void set_text(lv_obj_t *l, const char *t) {
    const char *cur = lv_label_get_text(l);
    if (!cur || strcmp(cur, t)) lv_label_set_text(l, t);
}

// Map dBm to bar units: -127 dBm (S0) .. -13 dBm (S9+60) -> 0..1000
static int smeter_units(int dbm) {
    int v = (dbm + 127) * 1000 / 114;
    return v < 0 ? 0 : v > 1000 ? 1000 : v;
}
static void smeter_text(int dbm, char *b, size_t n) {
    if (dbm <= -73) { int s = (dbm + 127) / 6; snprintf(b, n, "S%d", s < 0 ? 0 : s); }
    else snprintf(b, n, "S9+%d", dbm + 73);
}

void ui_render(const radio_t *r, uint32_t fa, int step_hz, bool wifi, int rssi, bool cw_tx) {
    char b[48];
    lvgl_port_lock(0);
    // Status bar
    if (wifi) snprintf(b, sizeof b, LV_SYMBOL_WIFI " %d", rssi); else snprintf(b, sizeof b, LV_SYMBOL_WIFI " --");
    set_text(lbl_wifi, b);
    lv_obj_set_style_text_color(lbl_wifi, !wifi ? COL_WARN : rssi > -70 ? COL_ACCENT : COL_WARN, 0);
    bool up = r->link == LINK_UP;
    snprintf(b, sizeof b, "%s%s", up ? "K4 " LV_SYMBOL_OK : r->link_text, r->tx ? "   TX" : "");
    set_text(lbl_link, b);
    lv_obj_set_style_text_color(lbl_link, r->tx ? COL_TX : up ? COL_ACCENT : COL_WARN, 0);

    set_text(lbl_cw, cw_tx ? "CW TX ON" : "CW TX off");
    lv_obj_set_style_text_color(lbl_cw, cw_tx ? COL_TX : COL_DIM, 0);

    // VFO
    if (up && fa) {
        snprintf(b, sizeof b, "%lu.%03lu.%02lu", (unsigned long)(fa / 1000000), (unsigned long)(fa / 1000 % 1000),
                 (unsigned long)(fa % 1000 / 10));
        set_text(lbl_freq, b);
        set_text(lbl_mode, radio_mode_name(r->main.mode));
        set_text(lbl_band, radio_band_name(r->band));
        uint32_t fb = r->vfo_b;
        snprintf(b, sizeof b, "B %lu.%03lu.%02lu  %s", (unsigned long)(fb / 1000000), (unsigned long)(fb / 1000 % 1000),
                 (unsigned long)(fb % 1000 / 10), radio_mode_name(r->sub.mode));
        set_text(lbl_vfob, b);
        snprintf(b, sizeof b, "%s%s%s%s", r->split ? "SPLIT " : "", r->sub_on ? "SUB " : "",
                 r->main.rit ? "RIT " : "", r->main.xit ? "XIT" : "");
        set_text(lbl_flags, b);
    } else {
        set_text(lbl_freq, "--.---.--");
        set_text(lbl_mode, "---"); set_text(lbl_band, ""); set_text(lbl_vfob, "B --"); set_text(lbl_flags, "");
    }
    snprintf(b, sizeof b, "Step %d%s", step_hz >= 1000 ? step_hz / 1000 : step_hz, step_hz >= 1000 ? "k" : "");
    set_text(lbl_step, b);

    // Meter: S-meter on receive, forward power on transmit (stage 3 adds full TX meters)
    if (up && r->tx) {
        int w = r->pc_range == 'H' ? r->tm_fwd : r->tm_fwd / 10;
        snprintf(b, sizeof b, "PO %dW", w);
        set_text(lbl_s, b);
        lv_bar_set_value(bar_s, w * 1000 / 110 > 1000 ? 1000 : w * 1000 / 110, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(bar_s, COL_TX, LV_PART_INDICATOR);
    } else {
        if (up) smeter_text(r->main.smh_dbm, b, sizeof b); else strcpy(b, "S --");
        set_text(lbl_s, b);
        lv_bar_set_value(bar_s, up ? smeter_units(r->main.smh_dbm) : 0, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(bar_s, COL_ACCENT, LV_PART_INDICATOR);
    }
    lv_obj_set_hidden(bar_sub, !(up && r->sub_on));
    if (up && r->sub_on) lv_bar_set_value(bar_sub, smeter_units(r->sub.smh_dbm), LV_ANIM_OFF);

    // Knob panels
    for (int k = 0; k < 4; k++) {
        char n[24], v[24];
        controls_knob_text(k, r, n, sizeof n, v, sizeof v);
        set_text(knob_name[k], n);
        set_text(knob_val[k], v);
    }
    lvgl_port_unlock();
}

void ui_set_event(const char *text) {
    lvgl_port_lock(0); set_text(lbl_event, text); lvgl_port_unlock();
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
