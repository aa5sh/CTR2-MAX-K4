// Settings screens. Everything that used to need the USB console can be done here.
// All callbacks run in the LVGL task (lock held). Slow work (WiFi scan, TCP test) goes to a worker task.
#include "settings_ui.h"
#include "ui.h"
#include "settings.h"
#include "net.h"
#include "k4link.h"
#include "keyer.h"
#include "sidetone.h"
#include "display.h"
#include "controls.h"
#include "radio.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_lvgl_port.h"
#include "esp_system.h"
#include "esp_app_desc.h"

static lv_obj_t *scr;          // the settings screen; pages are rebuilt into it
static lv_obj_t *kb;           // shared keyboard
static char pending_ssid[33];

static void page_menu(void);

// ------------------------------------------------------------ helpers
// Page changes delete the current page's widgets, so never do them inside one of those widgets'
// own event handlers: queue them to run right after the current event instead.
typedef void (*page_fn)(void);
static void run_page(void *fn) { ((page_fn)fn)(); }
static void go(page_fn fn) { lv_async_call(run_page, (void *)fn); }
static void show_main(void) { lv_screen_load(ui_main_screen()); }
static void close_cb(lv_event_t *e) { go(show_main); }
static void back_cb(lv_event_t *e) { go(page_menu); }

static lv_obj_t *page_begin(const char *title, bool back_to_menu) {
    lv_obj_clean(scr);
    kb = NULL;
    lv_obj_t *hdr = lv_obj_create(scr);
    lv_obj_remove_style_all(hdr);
    lv_obj_set_size(hdr, 240, 36);
    lv_obj_t *b = lv_button_create(hdr);
    lv_obj_set_size(b, 64, 30);
    lv_obj_align(b, LV_ALIGN_LEFT_MID, 4, 0);
    lv_obj_t *bl = lv_label_create(b);
    lv_label_set_text(bl, back_to_menu ? LV_SYMBOL_LEFT " Back" : LV_SYMBOL_CLOSE " Done");
    lv_obj_center(bl);
    lv_obj_add_event_cb(b, back_to_menu ? back_cb : close_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *t = lv_label_create(hdr);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
    lv_label_set_text(t, title);
    lv_obj_align(t, LV_ALIGN_RIGHT_MID, -8, 0);

    lv_obj_t *body = lv_obj_create(scr);
    lv_obj_set_size(body, 240, 284);
    lv_obj_set_pos(body, 0, 36);
    lv_obj_set_style_pad_all(body, 6, 0);
    lv_obj_set_style_pad_row(body, 6, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    return body;
}

static lv_obj_t *text(lv_obj_t *parent, const char *t, const lv_font_t *f) {
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, t);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    if (f) lv_obj_set_style_text_font(l, f, 0);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *t, lv_event_cb_t cb, void *ud) {
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_width(b, LV_PCT(100));
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, t);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    return b;
}

static lv_obj_t *row(lv_obj_t *parent, const char *name) {
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_t *l = lv_label_create(r);
    lv_label_set_text(l, name);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    return r;
}

static lv_obj_t *switch_row(lv_obj_t *parent, const char *name, bool on, lv_event_cb_t cb) {
    lv_obj_t *r = row(parent, name);
    lv_obj_t *s = lv_switch_create(r);
    lv_obj_align(s, LV_ALIGN_RIGHT_MID, 0, 0);
    if (on) lv_obj_add_state(s, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return s;
}

static lv_obj_t *slider_row(lv_obj_t *parent, const char *name, int min, int max, int val, lv_event_cb_t cb, lv_event_code_t when) {
    text(parent, name, NULL);
    lv_obj_t *s = lv_slider_create(parent);
    lv_obj_set_width(s, LV_PCT(92));
    lv_slider_set_range(s, min, max);
    lv_slider_set_value(s, val, LV_ANIM_OFF);
    lv_obj_add_event_cb(s, cb, when, NULL);
    return s;
}

static void kb_ready_cb(lv_event_t *e);
static void ta_focus_cb(lv_event_t *e) {
    lv_obj_t *ta = lv_event_get_target_obj(e);
    if (!kb) return;
    lv_keyboard_set_textarea(kb, ta);
    lv_keyboard_set_mode(kb, lv_obj_get_user_data(ta) ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_obj_set_hidden(kb, false);
    lv_obj_scroll_to_view(ta, LV_ANIM_ON);
}
static lv_obj_t *textarea(lv_obj_t *parent, const char *val, bool numeric) {
    lv_obj_t *ta = lv_textarea_create(parent);
    lv_textarea_set_one_line(ta, true);
    lv_obj_set_width(ta, LV_PCT(100));
    lv_textarea_set_text(ta, val);
    lv_obj_set_user_data(ta, numeric ? (void *)1 : NULL);
    if (numeric) lv_textarea_set_accepted_chars(ta, "0123456789.");
    lv_obj_add_event_cb(ta, ta_focus_cb, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(ta, ta_focus_cb, LV_EVENT_CLICKED, NULL);
    return ta;
}
static void make_keyboard(lv_event_cb_t on_ok) {
    kb = lv_keyboard_create(scr);
    lv_obj_set_size(kb, 240, 176);   // as big as the screen allows, with a larger font
    lv_obj_set_style_text_font(kb, &lv_font_montserrat_20, 0);
    lv_obj_set_style_pad_all(kb, 2, 0);
    lv_obj_set_style_pad_gap(kb, 2, 0);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_hidden(kb, true);
    lv_obj_add_event_cb(kb, on_ok ? on_ok : kb_ready_cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, kb_ready_cb, LV_EVENT_CANCEL, NULL);
}
static void kb_ready_cb(lv_event_t *e) { if (kb) lv_obj_set_hidden(kb, true); }

// ------------------------------------------------------------ WiFi
static lv_obj_t *wifi_list, *wifi_status, *wifi_pass_ta;
#define MAX_APS 16
static net_ap_t aps[MAX_APS];
static int n_aps;
static volatile bool scan_busy;

static void page_wifi(void);
static void wifi_connect_cb(lv_event_t *e) {
    settings_known_add(pending_ssid, lv_textarea_get_text(wifi_pass_ta));
    net_reconnect();
    k4link_restart();
    go(page_wifi);
}
static void show_pw_cb(lv_event_t *e) {
    lv_obj_t *s = lv_event_get_target_obj(e);
    lv_textarea_set_password_mode(wifi_pass_ta, !lv_obj_has_state(s, LV_STATE_CHECKED));
}
static void page_wifi_password(void) {
    char t[64];
    lv_obj_t *body = page_begin("WiFi", true);
    snprintf(t, sizeof t, "Network: %s", pending_ssid);
    text(body, t, &lv_font_montserrat_14);
    text(body, "Password", NULL);
    char saved[65] = "";
    settings_known_lookup(pending_ssid, saved);
    wifi_pass_ta = textarea(body, saved, false);
    lv_textarea_set_password_mode(wifi_pass_ta, false);   // shown while typing; the keys are small
    switch_row(body, "Show password", true, show_pw_cb);
    button(body, LV_SYMBOL_WIFI " Connect", wifi_connect_cb, NULL);
    make_keyboard(wifi_connect_cb);
    lv_obj_send_event(wifi_pass_ta, LV_EVENT_FOCUSED, NULL);
}
static void ap_pick_cb(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    strlcpy(pending_ssid, aps[i].ssid, sizeof pending_ssid);
    char pass[65];
    if (settings_known_lookup(pending_ssid, pass) || aps[i].open) {   // saved or open: connect with one tap
        settings_known_add(pending_ssid, aps[i].open ? "" : pass);
        net_reconnect(); k4link_restart(); go(page_wifi);
    } else go(page_wifi_password);
}
static void scan_task(void *arg) {
    int n = net_scan(aps, MAX_APS);
    lvgl_port_lock(0);
    n_aps = n;
    if (wifi_list && lv_obj_is_valid(wifi_list)) {
        lv_obj_clean(wifi_list);
        for (int i = 0; i < n; i++) {
            char t[64];
            bool saved = settings_known_lookup(aps[i].ssid, NULL);
            snprintf(t, sizeof t, "%s%s  (%d)", saved ? LV_SYMBOL_OK " " : "", aps[i].ssid, aps[i].rssi);
            button(wifi_list, t, ap_pick_cb, (void *)(intptr_t)i);
        }
        if (!n) text(wifi_list, "No networks found", NULL);
    }
    lvgl_port_unlock();
    scan_busy = false;
    vTaskDelete(NULL);
}
static void scan_cb(lv_event_t *e) {
    if (scan_busy) return;
    scan_busy = true;
    lv_obj_clean(wifi_list);
    text(wifi_list, "Scanning...", NULL);
    xTaskCreate(scan_task, "wscan", 4096, NULL, 4, NULL);
}
static char forget_ssid[KNOWN_MAX][33];
static void use_cb(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    char pass[65] = "";
    settings_known_lookup(forget_ssid[i], pass);
    settings_known_add(forget_ssid[i], pass);   // makes it preferred
    net_reconnect(); k4link_restart();
    go(page_wifi);
}
static void forget_cb(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    settings_known_forget(forget_ssid[i]);
    go(page_wifi);
}
static void rejoin_cb(lv_event_t *e) { net_reconnect(); k4link_restart(); go(page_wifi); }
static void page_wifi(void) {
    char t[160];
    lv_obj_t *body = page_begin("WiFi", true);
    net_status_t n = net_status();
    if (n.connected)
        snprintf(t, sizeof t, "%s\nConnected %s  %d dBm\nNode %s  ch %d", n.ssid, n.ip, n.rssi, n.bssid, n.channel);
    else
        snprintf(t, sizeof t, "Not connected\nPreferred: %s", g_settings.wifi_ssid[0] ? g_settings.wifi_ssid : "(none saved)");
    wifi_status = text(body, t, &lv_font_montserrat_14);
    if (n.connected && n.rssi < -75) text(body, "Weak signal: CW timing and tuning may lag. Move the CTR2 or the access point closer.", &lv_font_montserrat_10);
    lv_obj_t *scan_btn = button(body, LV_SYMBOL_REFRESH " Scan for networks", scan_cb, NULL);
    if (n.connected) button(body, LV_SYMBOL_LOOP " Rejoin strongest node", rejoin_cb, NULL);
    // Saved networks, each with Forget
    known_net_t k[KNOWN_MAX];
    int nk = settings_known_snapshot(k);
    if (nk) text(body, "Saved networks. The preferred one is used whenever it's in range; "
                       "tap Use to make a network preferred.", &lv_font_montserrat_10);
    for (int i = 0; i < nk; i++) {
        bool pref = !strcmp(k[i].ssid, g_settings.wifi_ssid);
        lv_obj_t *r = row(body, k[i].ssid);
        lv_obj_t *nl = lv_obj_get_child(r, 0);
        lv_obj_set_width(nl, 100);
        lv_label_set_long_mode(nl, LV_LABEL_LONG_MODE_DOTS);
        if (pref) lv_obj_set_style_text_color(nl, lv_palette_main(LV_PALETTE_GREEN), 0);
        strlcpy(forget_ssid[i], k[i].ssid, sizeof forget_ssid[i]);
        lv_obj_t *fb = lv_button_create(r);
        lv_obj_set_size(fb, 40, 32);
        lv_obj_align(fb, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_t *fl = lv_label_create(fb); lv_label_set_text(fl, LV_SYMBOL_TRASH); lv_obj_center(fl);
        lv_obj_add_event_cb(fb, forget_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *ub = lv_button_create(r);
        lv_obj_set_size(ub, 78, 32);
        lv_obj_align(ub, LV_ALIGN_RIGHT_MID, -44, 0);
        lv_obj_t *ul = lv_label_create(ub); lv_label_set_text(ul, pref ? LV_SYMBOL_OK " Pref" : "Use"); lv_obj_center(ul);
        if (pref) lv_obj_set_state(ub, LV_STATE_DISABLED, true);
        else lv_obj_add_event_cb(ub, use_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    text(body, "Networks in range (tap to connect)", &lv_font_montserrat_14);
    wifi_list = lv_obj_create(body);   // flex column of network buttons
    lv_obj_set_size(wifi_list, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(wifi_list, 2, 0);
    lv_obj_set_style_pad_row(wifi_list, 4, 0);
    lv_obj_set_flex_flow(wifi_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_send_event(scan_btn, LV_EVENT_CLICKED, NULL);   // scan as soon as the page opens
}
static void open_wifi_cb(lv_event_t *e) { go(page_wifi); }

// ------------------------------------------------------------ K4
static lv_obj_t *k4_ip, *k4_port, *k4_pass, *k4_pass_lbl, *k4_result;
static char probe_host[64]; static int probe_port; static int probe_err;
static void probe_task(void *arg) {
    probe_err = net_tcp_probe(probe_host, probe_port, 3000);
    lvgl_port_lock(0);
    if (k4_result && lv_obj_is_valid(k4_result))
        lv_label_set_text(k4_result, probe_err ? LV_SYMBOL_WARNING " No answer on that address/port"
                                               : LV_SYMBOL_OK " The K4 is answering");
    lvgl_port_unlock();
    vTaskDelete(NULL);
}
static int port_from_dd(void) { return lv_dropdown_get_selected(k4_port) == 0 ? 9200 : 9205; }
static void k4_port_cb(lv_event_t *e) {
    bool pw = port_from_dd() == 9205;
    lv_obj_set_hidden(k4_pass, !pw); lv_obj_set_hidden(k4_pass_lbl, !pw);
}
static void k4_test_cb(lv_event_t *e) {
    strlcpy(probe_host, lv_textarea_get_text(k4_ip), sizeof probe_host);
    probe_port = port_from_dd();
    lv_label_set_text(k4_result, "Testing...");
    xTaskCreate(probe_task, "probe", 4096, NULL, 4, NULL);
}
static void k4_save_cb(lv_event_t *e) {
    strlcpy(g_settings.k4_host, lv_textarea_get_text(k4_ip), sizeof g_settings.k4_host);
    g_settings.k4_port = port_from_dd();
    strlcpy(g_settings.k4_pass, lv_textarea_get_text(k4_pass), sizeof g_settings.k4_pass);
    settings_save();
    k4link_restart();
    lv_label_set_text(k4_result, LV_SYMBOL_OK " Saved, reconnecting");
}
static void page_k4(void) {
    lv_obj_t *body = page_begin("K4 Radio", true);
    radio_t r; radio_get(&r);
    char t[64]; snprintf(t, sizeof t, "Link: %s", r.link == LINK_UP ? "Connected" : r.link_text);
    text(body, t, &lv_font_montserrat_14);
    text(body, "K4 IP address", NULL);
    k4_ip = textarea(body, g_settings.k4_host, true);
    text(body, "Connection", NULL);
    k4_port = lv_dropdown_create(body);
    lv_obj_set_width(k4_port, LV_PCT(100));
    lv_dropdown_set_options(k4_port, "9200 CAT (recommended)\n9205 Remote server");
    lv_dropdown_set_selected(k4_port, g_settings.k4_port == 9205 ? 1 : 0);
    lv_obj_add_event_cb(k4_port, k4_port_cb, LV_EVENT_VALUE_CHANGED, NULL);
    k4_pass_lbl = text(body, "Remote server password", NULL);
    k4_pass = textarea(body, g_settings.k4_pass, false);
    lv_textarea_set_password_mode(k4_pass, true);
    k4_port_cb(NULL);
    lv_obj_t *r2 = lv_obj_create(body);
    lv_obj_remove_style_all(r2);
    lv_obj_set_size(r2, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r2, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(r2, 6, 0);
    lv_obj_t *bt = button(r2, "Test", k4_test_cb, NULL); lv_obj_set_width(bt, LV_PCT(48));
    lv_obj_t *bs = button(r2, LV_SYMBOL_SAVE " Save", k4_save_cb, NULL); lv_obj_set_width(bs, LV_PCT(48));
    k4_result = text(body, "", &lv_font_montserrat_14);
    make_keyboard(NULL);
}
static void open_k4_cb(lv_event_t *e) { go(page_k4); }

// ------------------------------------------------------------ CW & PTT
static lv_obj_t *cw_mode_dd, *cw_rev_sw;
static void cw_tx_cb(lv_event_t *e) {
    g_settings.cw_tx = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    keyer_set_tx(g_settings.cw_tx); settings_save();
}
static void ptt_cb(lv_event_t *e) {
    g_settings.ptt_enable = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED); settings_save();
}
static void vol_cb(lv_event_t *e) {
    g_settings.cw_vol = lv_slider_get_value(lv_event_get_target_obj(e));
    sidetone_set(0, g_settings.cw_vol);
}
static void vol_done_cb(lv_event_t *e) { settings_save(); }
static void kp_send(void) {
    radio_t r; radio_get(&r);
    g_settings.cw_mode_b = lv_dropdown_get_selected(cw_mode_dd) == 1;
    g_settings.cw_reverse = lv_obj_has_state(cw_rev_sw, LV_STATE_CHECKED);
    char b[16]; snprintf(b, sizeof b, "KP%c%c%03d;", g_settings.cw_mode_b ? 'B' : 'A', g_settings.cw_reverse ? 'R' : 'N',
                         r.kp_weight ? r.kp_weight : 100);
    k4link_send(b); k4link_send("KP;");
    settings_save();
}
static void kp_cb(lv_event_t *e) { kp_send(); }
static void pitch_cb(lv_event_t *e) {
    int hz = lv_slider_get_value(lv_event_get_target_obj(e)) / 10 * 10;
    g_settings.cw_tone = hz; settings_save();
    char b[16]; snprintf(b, sizeof b, "CW%02d;", hz / 10); k4link_send(b); k4link_send("CW;");
}
static void page_cw(void) {
    lv_obj_t *body = page_begin("CW & PTT", true);
    radio_t r; radio_get(&r);
    bool known = r.link == LINK_UP && r.kp_mode;
    switch_row(body, "Key the K4", keyer_tx(), cw_tx_cb);
    switch_row(body, "PTT on button 2", g_settings.ptt_enable, ptt_cb);
    slider_row(body, "Sidetone volume", 0, 100, g_settings.cw_vol, vol_cb, LV_EVENT_VALUE_CHANGED);
    lv_obj_add_event_cb(lv_obj_get_child(body, -1), vol_done_cb, LV_EVENT_RELEASED, NULL);
    slider_row(body, "Pitch (set on the K4)", 300, 900, known && r.cw_pitch ? r.cw_pitch : g_settings.cw_tone, pitch_cb, LV_EVENT_RELEASED);
    lv_obj_t *rw = row(body, "Iambic");
    cw_mode_dd = lv_dropdown_create(rw);
    lv_dropdown_set_options(cw_mode_dd, "A\nB");
    lv_obj_set_width(cw_mode_dd, 80);
    lv_obj_align(cw_mode_dd, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_dropdown_set_selected(cw_mode_dd, (known ? r.kp_mode == 'B' : g_settings.cw_mode_b) ? 1 : 0);
    lv_obj_add_event_cb(cw_mode_dd, kp_cb, LV_EVENT_VALUE_CHANGED, NULL);
    cw_rev_sw = switch_row(body, "Reverse paddles", known ? r.kp_reverse : g_settings.cw_reverse, kp_cb);
    char t[96]; snprintf(t, sizeof t, "Speed %d WPM and weight %d come from the K4 (speed: push+turn knob C).",
                         r.ks, r.kp_weight ? r.kp_weight : 100);
    text(body, t, &lv_font_montserrat_10);
}
static void open_cw_cb(lv_event_t *e) { go(page_cw); }

// ------------------------------------------------------------ Controls
static void slot_cb(lv_event_t *e) {
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    const uint8_t *list; ctrl_slot_info_t si = controls_slot_info(slot);
    int n = controls_fn_list(si.turn, &list);
    int sel = lv_dropdown_get_selected(lv_event_get_target_obj(e));
    if (sel < n) controls_slot_set(slot, list[sel]);
}
static void page_controls(void);
static void reset_cb(lv_event_t *e) { controls_reset_defaults(); go(page_controls); }
static void page_controls(void) {
    lv_obj_t *body = page_begin("Controls", true);
    static char opts_turn[512], opts_sw[512];
    const uint8_t *list; int n;
    opts_turn[0] = opts_sw[0] = 0;
    n = controls_fn_list(true, &list);
    for (int i = 0; i < n; i++) { strlcat(opts_turn, controls_fn_label(list[i]), sizeof opts_turn); if (i < n - 1) strlcat(opts_turn, "\n", sizeof opts_turn); }
    n = controls_fn_list(false, &list);
    for (int i = 0; i < n; i++) { strlcat(opts_sw, controls_fn_label(list[i]), sizeof opts_sw); if (i < n - 1) strlcat(opts_sw, "\n", sizeof opts_sw); }
    for (int s = 0; s < CTRL_SLOTS; s++) {
        ctrl_slot_info_t si = controls_slot_info(s);
        lv_obj_t *r = row(body, si.name);
        lv_obj_set_style_text_font(lv_obj_get_child(r, 0), &lv_font_montserrat_14, 0);
        lv_obj_t *dd = lv_dropdown_create(r);
        lv_obj_set_width(dd, 110);
        lv_obj_align(dd, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_dropdown_set_options_static(dd, si.turn ? opts_turn : opts_sw);
        n = controls_fn_list(si.turn, &list);
        int cur = controls_slot_get(s);
        for (int i = 0; i < n; i++) if (list[i] == cur) lv_dropdown_set_selected(dd, i);
        lv_obj_add_event_cb(dd, slot_cb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)s);
    }
    text(body, "Button 2 is PTT while 'PTT on button 2' is on.", &lv_font_montserrat_10);
    button(body, "Reset to defaults", reset_cb, NULL);
}
static void open_controls_cb(lv_event_t *e) { go(page_controls); }

// ------------------------------------------------------------ Display
static void bl_cb(lv_event_t *e) { g_settings.backlight = lv_slider_get_value(lv_event_get_target_obj(e)); display_set_backlight(g_settings.backlight); }
static void bl_done_cb(lv_event_t *e) { settings_save(); }
static void flip_cb(lv_event_t *e) { g_settings.lcd_flip = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED); settings_save(); }
static void reboot_cb(lv_event_t *e) { esp_restart(); }
static void page_display(void) {
    lv_obj_t *body = page_begin("Display", true);
    slider_row(body, "Brightness", 5, 100, g_settings.backlight, bl_cb, LV_EVENT_VALUE_CHANGED);
    lv_obj_add_event_cb(lv_obj_get_child(body, -1), bl_done_cb, LV_EVENT_RELEASED, NULL);
    switch_row(body, "Flip screen", g_settings.lcd_flip, flip_cb);
    text(body, "Flip takes effect after a restart.", &lv_font_montserrat_10);
    button(body, LV_SYMBOL_POWER " Restart", reboot_cb, NULL);
}
static void open_display_cb(lv_event_t *e) { go(page_display); }

// ------------------------------------------------------------ menu
static void page_menu(void) {
    lv_obj_t *body = page_begin("Settings", false);
    net_status_t n = net_status();
    radio_t r; radio_get(&r);
    char t[96];
    snprintf(t, sizeof t, LV_SYMBOL_WIFI "  WiFi  (%s)", n.connected ? n.ssid : "off");
    button(body, t, open_wifi_cb, NULL);
    snprintf(t, sizeof t, LV_SYMBOL_SETTINGS "  K4 Radio  (%s)", r.link == LINK_UP ? "up" : "down");
    button(body, t, open_k4_cb, NULL);
    button(body, LV_SYMBOL_AUDIO "  CW & PTT", open_cw_cb, NULL);
    button(body, LV_SYMBOL_SHUFFLE "  Knobs & buttons", open_controls_cb, NULL);
    button(body, LV_SYMBOL_IMAGE "  Display", open_display_cb, NULL);
    const esp_app_desc_t *d = esp_app_get_description();
    snprintf(t, sizeof t, "CTR2-K4 %s  IP %s", d->version, n.ip[0] ? n.ip : "-");
    text(body, t, &lv_font_montserrat_10);
}

void settings_ui_open(void) {
    if (!scr) {
        scr = lv_obj_create(NULL);
        lv_obj_set_scrollable(scr, false);
    }
    page_menu();
    lv_screen_load(scr);
}
