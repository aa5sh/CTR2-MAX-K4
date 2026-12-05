// Main screen: status bar, VFO, meters, knob panels. Also popups and the mode and band choosers.
#include "ui.h"
#include "controls.h"
#include "k4link.h"
#include "settings_ui.h"
#include "settings.h"
#include "battery.h"
#include <stdio.h>
#include <string.h>
#include "esp_lvgl_port.h"

#define COL_BG      lv_color_hex(0x0B0F14)
#define COL_PANEL   lv_color_hex(0x18202A)
#define COL_TEXT    lv_color_hex(0xE6EDF3)
#define COL_DIM     lv_color_hex(0x7D8590)
#define COL_ACCENT  lv_color_hex(0x3FB950)
#define COL_WARN    lv_color_hex(0xD29922)
#define COL_TX      lv_color_hex(0xF85149)
#define COL_INFO    lv_color_hex(0x58A6FF)
#define COL_TRACK   lv_color_hex(0x2D333B)

static lv_obj_t *scr_main;
static lv_obj_t *lbl_bat, *lbl_cw, *lbl_wifi, *lbl_link, *lbl_freq, *lbl_mode, *lbl_band, *lbl_step, *lbl_vfob, *lbl_flags;
static lv_obj_t *knob_name[4], *knob_val[4], *key_led[4], *btn_lbl[4];
// meter rows
#define MROWS 4
static lv_obj_t *m_lbl[MROWS], *m_bar[MROWS], *m_val[MROWS], *m_scale;
static lv_obj_t *popup, *popup_title, *popup_value;
static lv_timer_t *popup_timer;
static lv_obj_t *chooser;

lv_obj_t *ui_main_screen(void) { return scr_main; }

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

static lv_obj_t *meter_bar(lv_obj_t *parent, int x, int y, int w, int h) {
    lv_obj_t *b = lv_bar_create(parent);
    lv_obj_set_pos(b, x, y); lv_obj_set_size(b, w, h);
    lv_bar_set_range(b, 0, 1000);
    lv_obj_set_style_bg_color(b, COL_TRACK, LV_PART_MAIN);
    lv_obj_set_style_bg_color(b, COL_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_radius(b, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(b, 2, LV_PART_INDICATOR);
    lv_obj_set_style_anim_duration(b, 0, 0);
    lv_obj_set_clickable(b, false);
    return b;
}

static void set_text(lv_obj_t *l, const char *t) {
    const char *cur = lv_label_get_text(l);
    if (!cur || strcmp(cur, t)) lv_label_set_text(l, t);
}

// ---------------------------------------------------------------- popups
static void popup_hide(lv_timer_t *t) { lv_obj_set_hidden(popup, true); }

static void popup_show_locked(const char *title, const char *value) {
    set_text(popup_title, title);
    set_text(popup_value, value);
    lv_obj_set_hidden(popup, false);
    lv_obj_move_foreground(popup);
    lv_timer_reset(popup_timer);
    lv_timer_resume(popup_timer);
}

void ui_popup(const char *title, const char *value) {
    lvgl_port_lock(0); popup_show_locked(title, value); lvgl_port_unlock();
}

// ---------------------------------------------------------------- choosers
// Delete asynchronously: closing usually happens inside an event of one of the chooser's own children
static void chooser_close(void) { if (chooser) { lv_obj_delete_async(chooser); chooser = NULL; } }
static void chooser_close_cb(lv_event_t *e) { chooser_close(); }

static const char *MODE_MAP[] = {"LSB", "USB", "\n", "CW", "CW-R", "\n", "DATA", "DATA-R", "\n", "AM", "FM", "\n", "Cancel", ""};
static const int MODE_DIGITS[] = {1, 2, 3, 7, 6, 9, 5, 4};
static const char *BAND_MAP[] = {"160", "80", "60", "\n", "40", "30", "20", "\n", "17", "15", "12", "\n", "10", "6", "Cancel", ""};

static void mode_cb(lv_event_t *e) {
    lv_obj_t *m = lv_event_get_target_obj(e);
    uint32_t i = lv_buttonmatrix_get_selected_button(m);
    if (i < 8) { char c[8]; snprintf(c, sizeof c, "MD%d;", MODE_DIGITS[i]); k4link_send(c); }   // 8 = Cancel
    chooser_close();
}
static void band_cb(lv_event_t *e) {
    lv_obj_t *m = lv_event_get_target_obj(e);
    uint32_t i = lv_buttonmatrix_get_selected_button(m);
    if (i <= 10) { char c[8]; snprintf(c, sizeof c, "BN%02lu;", (unsigned long)i); k4link_send(c); }   // 11 = Cancel
    chooser_close();
}

static void chooser_open_locked(const char *title, const char **map, lv_event_cb_t cb) {
    chooser_close();
    // Full-screen dimmed backdrop: tapping outside the box closes the chooser
    chooser = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(chooser);
    lv_obj_set_size(chooser, 240, 320);
    lv_obj_set_style_bg_color(chooser, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(chooser, LV_OPA_60, 0);
    lv_obj_set_clickable(chooser, true);
    lv_obj_add_event_cb(chooser, chooser_close_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *box = lv_obj_create(chooser);
    lv_obj_set_size(box, 232, 270);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, COL_PANEL, 0);
    lv_obj_set_style_border_color(box, COL_INFO, 0);
    lv_obj_set_style_pad_all(box, 6, 0);
    lv_obj_set_scrollable(box, false);
    lv_obj_t *t = label(box, &lv_font_montserrat_20, COL_TEXT, title);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 2, 0);
    lv_obj_t *m = lv_buttonmatrix_create(box);
    lv_buttonmatrix_set_map(m, map);
    lv_obj_set_size(m, 218, 226);
    lv_obj_align(m, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(m, &lv_font_montserrat_20, 0);
    lv_obj_add_event_cb(m, cb, LV_EVENT_VALUE_CHANGED, NULL);
}

void ui_open_mode_menu(void) { lvgl_port_lock(0); chooser_open_locked("Mode", MODE_MAP, mode_cb); lvgl_port_unlock(); }
void ui_open_band_menu(void) { lvgl_port_lock(0); chooser_open_locked("Band", BAND_MAP, band_cb); lvgl_port_unlock(); }
void ui_open_settings(void) { lvgl_port_lock(0); chooser_close(); settings_ui_open(); lvgl_port_unlock(); }

// ---------------------------------------------------------------- touch
static void on_touch(lv_event_t *e) {
    lv_point_t pt; lv_indev_get_point(lv_indev_active(), &pt);
    if (pt.y < 24) { chooser_close(); settings_ui_open(); }   // the status bar opens Settings
}
static void mode_tap_cb(lv_event_t *e) { chooser_open_locked("Mode", MODE_MAP, mode_cb); }
static void band_tap_cb(lv_event_t *e) { chooser_open_locked("Band", BAND_MAP, band_cb); }

// A label that is easy to hit: clickable with a generous invisible margin
static void make_tappable(lv_obj_t *l, lv_event_cb_t cb) {
    lv_obj_set_clickable(l, true);
    lv_obj_set_ext_click_area(l, 14);
    lv_obj_add_event_cb(l, cb, LV_EVENT_CLICKED, NULL);
}

// ---------------------------------------------------------------- build
void ui_init(void) {
    lvgl_port_lock(0);
    scr_main = lv_screen_active();
    lv_obj_t *scr = scr_main;
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_clickable(scr, true);
    lv_obj_add_event_cb(scr, on_touch, LV_EVENT_PRESSED, NULL);

    // Status bar (tap to open Settings)
    lbl_link = label(scr, &lv_font_montserrat_14, COL_WARN, "K4 --");
    lv_obj_set_pos(lbl_link, 6, 3);
    lbl_cw = label(scr, &lv_font_montserrat_14, COL_DIM, "");
    lv_obj_align(lbl_cw, LV_ALIGN_TOP_MID, 14, 3);
    lbl_wifi = label(scr, &lv_font_montserrat_14, COL_WARN, LV_SYMBOL_WIFI " --");
    lv_obj_align(lbl_wifi, LV_ALIGN_TOP_RIGHT, -6, 3);
    lbl_bat = label(scr, &lv_font_montserrat_14, COL_ACCENT, "");
    lv_obj_set_hidden(lbl_bat, true);

    // VFO panel (tap mode or band to choose)
    lv_obj_t *v = panel(scr, 4, 22, 232, 78);
    lbl_mode = label(v, &lv_font_montserrat_14, COL_INFO, "---");
    lv_obj_set_pos(lbl_mode, 0, 0);
    lbl_band = label(v, &lv_font_montserrat_14, COL_INFO, "");
    lv_obj_set_pos(lbl_band, 76, 0);
    lv_obj_set_width(lbl_mode, 64);   // fixed widths give big, stable touch targets
    lv_obj_set_width(lbl_band, 64);
    lv_obj_set_clickable(v, true);    // let the panel pass clicks to its tappable labels
    make_tappable(lbl_mode, mode_tap_cb);
    make_tappable(lbl_band, band_tap_cb);
    lbl_flags = label(v, &lv_font_montserrat_14, COL_WARN, "");
    lv_obj_align(lbl_flags, LV_ALIGN_TOP_RIGHT, 0, 0);
    lbl_freq = label(v, &lv_font_montserrat_40, COL_ACCENT, "--.---.--");
    lv_obj_align(lbl_freq, LV_ALIGN_RIGHT_MID, 0, 0);
    lbl_vfob = label(v, &lv_font_montserrat_14, COL_DIM, "B --");
    lv_obj_align(lbl_vfob, LV_ALIGN_BOTTOM_LEFT, 0, 2);
    lbl_step = label(v, &lv_font_montserrat_14, COL_DIM, "");
    lv_obj_align(lbl_step, LV_ALIGN_BOTTOM_RIGHT, 0, 2);

    // Meter panel: 4 rows of label + bar + value
    lv_obj_t *m = panel(scr, 4, 103, 232, 58);
    lv_obj_set_style_pad_all(m, 3, 0);
    for (int i = 0; i < MROWS; i++) {
        int y = i * 13;
        m_lbl[i] = label(m, &lv_font_montserrat_10, COL_DIM, "");
        lv_obj_set_pos(m_lbl[i], 1, y);
        m_bar[i] = meter_bar(m, 30, y + 1, 150, 10);
        m_val[i] = label(m, &lv_font_montserrat_10, COL_TEXT, "");
        lv_obj_set_pos(m_val[i], 186, y);
    }
    m_scale = label(m, &lv_font_montserrat_10, COL_DIM, "1   3   5   7   9  +20 +40 +60");
    lv_obj_set_pos(m_scale, 30, 13);

    // Knob panels like the hardware: A over B on the left, C over D on the right
    for (int k = 0; k < 4; k++) {
        lv_obj_t *p = panel(scr, 4 + (k / 2) * 118, 164 + (k % 2) * 55, 114, 52);
        knob_name[k] = label(p, &lv_font_montserrat_10, COL_DIM, "");
        knob_val[k] = label(p, &lv_font_montserrat_28, COL_TEXT, "--");
        lv_obj_align(knob_val[k], LV_ALIGN_BOTTOM_RIGHT, 0, 4);
    }

    // Bottom strip laid out like the hardware: buttons 1/2 on the left, 3/4 on the right,
    // key indicators between them
    lv_obj_t *ev = panel(scr, 4, 274, 232, 44);
    lv_obj_set_style_pad_all(ev, 3, 0);
    for (int i = 0; i < 4; i++) {
        btn_lbl[i] = label(ev, &lv_font_montserrat_14, COL_TEXT, "");
        lv_obj_set_width(btn_lbl[i], 82);
        lv_label_set_long_mode(btn_lbl[i], LV_LABEL_LONG_MODE_CLIP);
        bool right = i >= 2;
        lv_obj_set_style_text_align(btn_lbl[i], right ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(btn_lbl[i], right ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, 0, (i % 2) ? 20 : 1);
    }
    static const char *keys[4] = {"DIT", "DAH", "KEY", "PTT"};
    for (int i = 0; i < 4; i++) {
        key_led[i] = label(ev, &lv_font_montserrat_10, COL_DIM, keys[i]);
        lv_obj_align(key_led[i], LV_ALIGN_TOP_MID, (i % 2) ? 14 : -14, (i / 2) ? 22 : 3);
    }

    // Popup (value / mode / band changes)
    popup = lv_obj_create(lv_layer_top());
    lv_obj_set_size(popup, 200, 96);
    lv_obj_align(popup, LV_ALIGN_CENTER, 0, -20);
    lv_obj_set_style_bg_color(popup, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_bg_opa(popup, LV_OPA_90, 0);
    lv_obj_set_style_border_color(popup, COL_INFO, 0);
    lv_obj_set_style_border_width(popup, 2, 0);
    lv_obj_set_scrollable(popup, false);
    lv_obj_set_clickable(popup, false);
    popup_title = label(popup, &lv_font_montserrat_20, COL_DIM, "");
    lv_obj_align(popup_title, LV_ALIGN_TOP_MID, 0, -6);
    popup_value = label(popup, &lv_font_montserrat_40, COL_TEXT, "");
    lv_obj_align(popup_value, LV_ALIGN_BOTTOM_MID, 0, 6);
    lv_obj_set_hidden(popup, true);
    popup_timer = lv_timer_create(popup_hide, 1200, NULL);
    lv_timer_pause(popup_timer);

    lvgl_port_unlock();
}

// ---------------------------------------------------------------- render
static int smeter_units(int dbm) { int v = (dbm + 127) * 1000 / 114; return v < 0 ? 0 : v > 1000 ? 1000 : v; }
static void smeter_text(int dbm, char *b, size_t n) {
    if (dbm <= -73) { int s = (dbm + 127) / 6; snprintf(b, n, "S%d", s < 0 ? 0 : s); }
    else snprintf(b, n, "S9+%d", dbm + 73);
}
static void meter_row(int i, const char *name, int units, const char *val, lv_color_t col) {
    set_text(m_lbl[i], name);
    lv_obj_set_hidden(m_lbl[i], false); lv_obj_set_hidden(m_bar[i], false); lv_obj_set_hidden(m_val[i], false);
    lv_bar_set_value(m_bar[i], units < 0 ? 0 : units > 1000 ? 1000 : units, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(m_bar[i], col, LV_PART_INDICATOR);
    set_text(m_val[i], val);
}
static void meter_hide(int i) { lv_obj_set_hidden(m_lbl[i], true); lv_obj_set_hidden(m_bar[i], true); lv_obj_set_hidden(m_val[i], true); }

void ui_render(const radio_t *r, uint32_t fa, int step_hz, bool wifi, int rssi, bool cw_tx) {
    char b[48];
    static int last_mode = -1, last_band = -1;
    lvgl_port_lock(0);
    if (lv_screen_active() != scr_main) { lvgl_port_unlock(); return; }
    bool up = r->link == LINK_UP;

    // Status bar
    if (wifi) snprintf(b, sizeof b, LV_SYMBOL_WIFI " %d", rssi); else snprintf(b, sizeof b, LV_SYMBOL_WIFI " --");
    set_text(lbl_wifi, b);
    lv_obj_set_style_text_color(lbl_wifi, !wifi ? COL_WARN : rssi > -70 ? COL_ACCENT : COL_WARN, 0);
    snprintf(b, sizeof b, "%s", up ? "K4 " LV_SYMBOL_OK : r->link_text);
    set_text(lbl_link, b);
    lv_obj_set_style_text_color(lbl_link, up ? COL_ACCENT : COL_WARN, 0);
    // Battery, left of the WiFi indicator; hidden when the battery switch is off
    battery_t bt = battery_get();
    static bool was_low;
    lv_obj_set_hidden(lbl_bat, !bt.present);
    if (bt.present) {
        const char *sym = bt.pct >= 85 ? LV_SYMBOL_BATTERY_FULL : bt.pct >= 60 ? LV_SYMBOL_BATTERY_3 :
                          bt.pct >= 35 ? LV_SYMBOL_BATTERY_2 : bt.pct >= 10 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
        snprintf(b, sizeof b, "%s%d%%", sym, bt.pct);
        set_text(lbl_bat, b);
        lv_obj_set_style_text_color(lbl_bat, bt.low ? COL_TX : bt.pct < 20 ? COL_WARN : COL_DIM, 0);
        lv_obj_align_to(lbl_bat, lbl_wifi, LV_ALIGN_OUT_LEFT_MID, -6, 0);
        lv_obj_align_to(lbl_cw, lbl_bat, LV_ALIGN_OUT_LEFT_MID, -8, 0);
        if (bt.low && !was_low) popup_show_locked("Battery low", "Plug in USB");
    }
    else lv_obj_align(lbl_cw, LV_ALIGN_TOP_MID, 14, 3);
    was_low = bt.present && bt.low;
    set_text(lbl_cw, r->tx ? "TX" : cw_tx ? "CW" : "CW off");
    lv_obj_set_style_text_color(lbl_cw, r->tx ? COL_TX : cw_tx ? COL_ACCENT : COL_DIM, 0);

    // VFO
    if (up && fa) {
        snprintf(b, sizeof b, "%lu.%03lu.%02lu", (unsigned long)(fa / 1000000), (unsigned long)(fa / 1000 % 1000),
                 (unsigned long)(fa % 1000 / 10));
        set_text(lbl_freq, b);
        lv_obj_set_style_text_color(lbl_freq, r->tx ? COL_TX : COL_ACCENT, 0);
        snprintf(b, sizeof b, "%s " LV_SYMBOL_DOWN, radio_mode_name(r->main.mode)); set_text(lbl_mode, b);
        snprintf(b, sizeof b, "%s " LV_SYMBOL_DOWN, radio_band_name(r->band)); set_text(lbl_band, b);
        uint32_t fb = r->vfo_b;
        snprintf(b, sizeof b, "B %lu.%03lu.%02lu %s", (unsigned long)(fb / 1000000), (unsigned long)(fb / 1000 % 1000),
                 (unsigned long)(fb % 1000 / 10), radio_mode_name(r->sub.mode));
        set_text(lbl_vfob, b);
        snprintf(b, sizeof b, "%s%s%s%s", r->split ? "SPLIT " : "", r->sub_on ? "SUB " : "",
                 r->main.rit ? "RIT " : "", r->main.xit ? "XIT" : "");
        set_text(lbl_flags, b);
        // Mode / band change popups (not on the first state after connecting)
        if (last_mode > 0 && r->main.mode != last_mode) popup_show_locked("Mode", radio_mode_name(r->main.mode));
        if (last_band >= 0 && r->band != last_band && r->band >= 0) popup_show_locked("Band", radio_band_name(r->band));
        last_mode = r->main.mode; last_band = r->band;
    } else {
        set_text(lbl_freq, "--.---.--");
        set_text(lbl_mode, "---"); set_text(lbl_band, ""); set_text(lbl_vfob, "B --"); set_text(lbl_flags, "");
        last_mode = -1; last_band = -1;
    }
    snprintf(b, sizeof b, "Step %d%s", step_hz >= 1000 ? step_hz / 1000 : step_hz, step_hz >= 1000 ? "k" : "");
    set_text(lbl_step, b);

    // Meters
    if (up && r->tx) {
        lv_obj_set_hidden(m_scale, true);
        int w = r->pc_range == 'H' ? r->tm_fwd : r->tm_fwd / 10;
        int wmax = r->pc_range == 'H' ? 110 : 10;
        snprintf(b, sizeof b, "%dW", w);                    meter_row(0, "PO", w * 1000 / wmax, b, COL_TX);
        int swr = r->tm_swr10 < 10 ? 10 : r->tm_swr10;      // 1.0 .. 3.0+ across the bar
        snprintf(b, sizeof b, "%d.%d", swr / 10, swr % 10); meter_row(1, "SWR", (swr - 10) * 1000 / 20, b, swr >= 20 ? COL_TX : COL_ACCENT);
        snprintf(b, sizeof b, "%d", r->tm_alc);             meter_row(2, "ALC", r->tm_alc * 1000 / 10, b, r->tm_alc > 7 ? COL_WARN : COL_INFO);
        snprintf(b, sizeof b, "%ddB", r->tm_cmp);           meter_row(3, "CMP", r->tm_cmp * 1000 / 25, b, COL_INFO);
    } else {
        if (up) smeter_text(r->main.smh_dbm, b, sizeof b); else strcpy(b, "--");
        meter_row(0, "Main", up ? smeter_units(r->main.smh_dbm) : 0, b, COL_ACCENT);
        meter_hide(1);
        lv_obj_set_hidden(m_scale, false);
        if (up && r->sub_on) {
            smeter_text(r->sub.smh_dbm, b, sizeof b);
            meter_row(2, "Sub", smeter_units(r->sub.smh_dbm), b, COL_INFO);
        } else meter_hide(2);
        meter_hide(3);
    }

    // Button legend (press function; button 2 is PTT while PTT is enabled)
    for (int i = 0; i < 4; i++) {
        int fn = controls_button_map(i)->press;
        snprintf(b, sizeof b, "%d %s", i + 1, (i == 1 && g_settings.ptt_enable) ? "PTT" : controls_fn_label(fn));
        set_text(btn_lbl[i], b);
        lv_obj_set_style_text_color(btn_lbl[i], (i == 1 && g_settings.ptt_enable) ? COL_TX : COL_TEXT, 0);
    }

    // Knob panels
    for (int k = 0; k < 4; k++) {
        char n[32], v[24];
        controls_knob_text(k, r, n, sizeof n, v, sizeof v);
        set_text(knob_name[k], n);
        set_text(knob_val[k], v);
    }
    lvgl_port_unlock();
}

void ui_set_event(const char *text) { (void)text; }   // the bottom strip now shows the button legend

void ui_set_keys(uint8_t bits) {
    static uint8_t last = 0xFF;
    if (bits == last) return;
    last = bits;
    lvgl_port_lock(0);
    for (int i = 0; i < 4; i++) lv_obj_set_style_text_color(key_led[i], (bits >> i) & 1 ? COL_TX : COL_DIM, 0);
    lvgl_port_unlock();
}
