#include "controls.h"
#include "k4link.h"
#include "settings.h"
#include "keyer.h"
#include "ui.h"
#include <stdio.h>
#include <string.h>
#include "esp_timer.h"
#include "nvs.h"

#define TUNE_SEND_MS   50    // pace FA/FB sets while turning
#define TUNE_QUIET_MS  400   // ignore the radio's echo this long after the last turn
#define MAP_VERSION    1

static const knob_map_t DEF_KNOBS[5] = {
    /* A */ { FN_AF_MAIN,  FN_AF_SUB,      FN_AF_MUTE, FN_SUB_RX },
    /* B */ { FN_RF_MAIN,  FN_NR_LEVEL,    FN_NR,      FN_NB },
    /* C */ { FN_POWER,    FN_KEYER_SPEED, FN_MODE_MENU, FN_CW_TX },
    /* D */ { FN_BW_MAIN,  FN_SHIFT_MAIN,  FN_ANF,     FN_SETTINGS },
    /* E */ { FN_VFO_A,    FN_VFO_A_FAST,  FN_STEP,    FN_RIT_CLEAR },
};
static const button_map_t DEF_BUTTONS[4] = {
    /* 1 */ { FN_BAND_UP,   FN_BAND_MENU },
    /* 2 */ { FN_MODE_NEXT, FN_MODE_PREV },   // unused while PTT is enabled
    /* 3 */ { FN_SPLIT,     FN_RIT },
    /* 4 */ { FN_SUB_RX,    FN_SETTINGS },
};
static knob_map_t knobs[5];
static button_map_t buttons[4];

static const char *LABELS[FN_COUNT] = {
    [FN_NONE] = "--", [FN_VFO_A] = "VFO A", [FN_AF_MAIN] = "AF", [FN_AF_SUB] = "AF Sub",
    [FN_RF_MAIN] = "RF", [FN_RF_SUB] = "RF Sub", [FN_POWER] = "PWR", [FN_KEYER_SPEED] = "WPM",
    [FN_BW_MAIN] = "BW", [FN_BW_SUB] = "BW Sub", [FN_SHIFT_MAIN] = "Shift", [FN_MIC_GAIN] = "Mic",
    [FN_COMP] = "Comp", [FN_BAND_UP] = "Band+", [FN_BAND_DN] = "Band-", [FN_MODE_NEXT] = "Mode+",
    [FN_MODE_PREV] = "Mode-", [FN_SPLIT] = "Split", [FN_SUB_RX] = "Sub RX", [FN_AF_MUTE] = "Mute",
    [FN_NB] = "NB", [FN_NR] = "NR", [FN_ANF] = "ANF", [FN_STEP] = "Step", [FN_RIT_CLEAR] = "RIT Clr",
    [FN_VFO_B] = "VFO B", [FN_RIT_OFFSET] = "RIT/XIT", [FN_NR_LEVEL] = "NR Lvl", [FN_VFO_A_FAST] = "VFO A x100",
    [FN_CW_TX] = "CW TX", [FN_SETTINGS] = "Settings", [FN_MODE_MENU] = "Mode menu", [FN_BAND_MENU] = "Band menu",
    [FN_RIT] = "RIT", [FN_XIT] = "XIT",
};
static const uint8_t TURN_FNS[] = { FN_NONE, FN_VFO_A, FN_VFO_A_FAST, FN_VFO_B, FN_AF_MAIN, FN_AF_SUB, FN_RF_MAIN,
    FN_RF_SUB, FN_POWER, FN_KEYER_SPEED, FN_BW_MAIN, FN_BW_SUB, FN_SHIFT_MAIN, FN_RIT_OFFSET, FN_NR_LEVEL,
    FN_MIC_GAIN, FN_COMP };
static const uint8_t SWITCH_FNS[] = { FN_NONE, FN_BAND_UP, FN_BAND_DN, FN_BAND_MENU, FN_MODE_NEXT, FN_MODE_PREV,
    FN_MODE_MENU, FN_SPLIT, FN_SUB_RX, FN_AF_MUTE, FN_NB, FN_NR, FN_ANF, FN_RIT, FN_XIT, FN_RIT_CLEAR, FN_STEP,
    FN_CW_TX, FN_SETTINGS };

const char *controls_fn_label(int fn) { return (fn >= 0 && fn < FN_COUNT && LABELS[fn]) ? LABELS[fn] : "?"; }
const knob_map_t *controls_knob_map(int k) { return &knobs[k]; }
const button_map_t *controls_button_map(int b) { return &buttons[b]; }
int controls_fn_list(bool turn, const uint8_t **list) {
    *list = turn ? TURN_FNS : SWITCH_FNS;
    return turn ? sizeof TURN_FNS : sizeof SWITCH_FNS;
}

// ---- persistence and slots
static void save_map(void) {
    uint8_t blob[1 + sizeof knobs + sizeof buttons];
    blob[0] = MAP_VERSION;
    memcpy(blob + 1, knobs, sizeof knobs);
    memcpy(blob + 1 + sizeof knobs, buttons, sizeof buttons);
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READWRITE, &h) == ESP_OK) { nvs_set_blob(h, "ctlmap", blob, sizeof blob); nvs_commit(h); nvs_close(h); }
}

void controls_reset_defaults(void) {
    memcpy(knobs, DEF_KNOBS, sizeof knobs);
    memcpy(buttons, DEF_BUTTONS, sizeof buttons);
    save_map();
}

void controls_init(void) {
    memcpy(knobs, DEF_KNOBS, sizeof knobs);
    memcpy(buttons, DEF_BUTTONS, sizeof buttons);
    uint8_t blob[1 + sizeof knobs + sizeof buttons]; size_t n = sizeof blob;
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_blob(h, "ctlmap", blob, &n) == ESP_OK && n == sizeof blob && blob[0] == MAP_VERSION) {
            memcpy(knobs, blob + 1, sizeof knobs);
            memcpy(buttons, blob + 1 + sizeof knobs, sizeof buttons);
        }
        nvs_close(h);
    }
}

static uint8_t *slot_ptr(int s) {
    if (s < 20) { knob_map_t *k = &knobs[s / 4]; uint8_t *f[4] = { &k->turn, &k->push_turn, &k->press, &k->hold }; return f[s % 4]; }
    s -= 20; button_map_t *b = &buttons[s / 2];
    return s % 2 ? &b->hold : &b->press;
}

ctrl_slot_info_t controls_slot_info(int s) {
    static char names[CTRL_SLOTS][24];
    static const char *KA[4] = {"turn", "push+turn", "press", "hold"};
    if (s < 20) snprintf(names[s], sizeof names[s], "Knob %c %s", 'A' + s / 4, KA[s % 4]);
    else snprintf(names[s], sizeof names[s], "Button %d %s", (s - 20) / 2 + 1, (s - 20) % 2 ? "hold" : "press");
    return (ctrl_slot_info_t){ names[s], s < 20 && s % 4 < 2 };
}
int controls_slot_get(int s) { return *slot_ptr(s); }
void controls_slot_set(int s, int fn) { *slot_ptr(s) = fn; save_map(); }

// ---- tuning
static const int STEPS[] = {1, 10, 100, 1000};
static int step_idx = 1;
int controls_step_hz(void) { return STEPS[step_idx]; }

typedef struct { uint32_t target; bool pending; int64_t t_turn, t_send; } tune_t;
static tune_t tune[2];   // 0 = VFO A, 1 = VFO B

static int64_t ms(void) { return esp_timer_get_time() / 1000; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

uint32_t controls_vfo_a(const radio_t *r) {
    if (tune[0].target && ms() - tune[0].t_turn < TUNE_QUIET_MS) return tune[0].target;
    return r->vfo_a;
}

static void tune_by(int v, const radio_t *r, int delta, int mult) {
    tune_t *t = &tune[v];
    uint32_t cur = v ? r->vfo_b : r->vfo_a;
    if (r->link != LINK_UP || !cur) return;
    int64_t now = ms();
    if (!t->target || now - t->t_turn >= TUNE_QUIET_MS) t->target = cur;
    int step = STEPS[step_idx] * mult;
    int64_t f = (int64_t)t->target + (int64_t)delta * step;
    if (step > 1) f = (f / step) * step;
    t->target = f < 100000 ? 100000 : f > 54000000 ? 54000000 : f;
    t->pending = true;
    t->t_turn = now;
}

// ---- optimistic updates
typedef struct { int fn; int v; } upd_t;
static void apply_upd(radio_t *r, void *c) {
    upd_t *u = c;
    switch (u->fn) {
    case FN_AF_MAIN: r->main.af = u->v; break;     case FN_AF_SUB: r->sub.af = u->v; break;
    case FN_RF_MAIN: r->main.rg = u->v; break;     case FN_RF_SUB: r->sub.rg = u->v; break;
    case FN_POWER: r->pc = u->v; break;            case FN_KEYER_SPEED: r->ks = u->v; break;
    case FN_BW_MAIN: r->main.bw_10hz = u->v; break; case FN_BW_SUB: r->sub.bw_10hz = u->v; break;
    case FN_SHIFT_MAIN: r->main.is_10hz = u->v; break;
    case FN_MIC_GAIN: r->mg = u->v; break;         case FN_COMP: r->cp = u->v; break;
    case FN_RIT_OFFSET: r->main.ro_hz = u->v; break;
    case FN_NR_LEVEL: r->main.nr_level = u->v; r->main.nr = true; break;
    }
}
static void local(int fn, int v) { upd_t u = { fn, v }; radio_update(apply_upd, &u); }

static void turn(int fn, int d, const radio_t *r, bool *show) {
    char c[32];
    int v = 0;
    *show = true;
    switch (fn) {
    case FN_VFO_A: tune_by(0, r, d, 1); *show = false; return;
    case FN_VFO_A_FAST: tune_by(0, r, d, 100); *show = false; return;
    case FN_VFO_B: tune_by(1, r, d, 1); return;
    case FN_AF_MAIN: v = clampi(r->main.af + d, 0, 60); snprintf(c, sizeof c, "AG%03d;", v); break;
    case FN_AF_SUB:  v = clampi(r->sub.af + d, 0, 60);  snprintf(c, sizeof c, "AG$%03d;", v); break;
    case FN_RF_MAIN: v = clampi(r->main.rg - d, 0, 60); snprintf(c, sizeof c, "RG-%02d;", v); break;
    case FN_RF_SUB:  v = clampi(r->sub.rg - d, 0, 60);  snprintf(c, sizeof c, "RG$-%02d;", v); break;
    case FN_POWER:
        if (r->pc_range == 'H') { v = clampi(r->pc + d, 1, 110); snprintf(c, sizeof c, "PC%03dH;", v); }
        else                    { v = clampi(r->pc + d, 1, 100); snprintf(c, sizeof c, "PC%03d%c;", v, r->pc_range); }
        break;
    case FN_KEYER_SPEED: v = clampi(r->ks + d, 8, 100); snprintf(c, sizeof c, "KS%03d;", v); break;
    case FN_BW_MAIN: case FN_BW_SUB: {
        int cur = fn == FN_BW_MAIN ? r->main.bw_10hz : r->sub.bw_10hz;
        int st = cur < 100 ? 5 : 10;
        v = clampi(cur + d * st, 5, 1000);
        snprintf(c, sizeof c, fn == FN_BW_MAIN ? "BW%04d;" : "BW$%04d;", v);
        break;
    }
    case FN_SHIFT_MAIN: v = clampi(r->main.is_10hz + d, 0, 999); snprintf(c, sizeof c, "IS%04d;", v); break;
    case FN_MIC_GAIN: v = clampi(r->mg + d, 0, 80); snprintf(c, sizeof c, "MG%03d;", v); break;
    case FN_COMP:     v = clampi(r->cp + d, 0, 30); snprintf(c, sizeof c, "CP%03d;", v); break;
    case FN_RIT_OFFSET: v = clampi(r->main.ro_hz + d * 10, -9990, 9990);
        snprintf(c, sizeof c, "RO%c%04d;", v < 0 ? '-' : '+', v < 0 ? -v : v); break;
    case FN_NR_LEVEL: v = clampi(r->main.nr_level + d, 1, 10); snprintf(c, sizeof c, "NR%02d1;", v); break;
    default: *show = false; return;
    }
    if (k4link_send(c)) local(fn, v);
}

static void press(int fn, const radio_t *r) {
    char b[12];
    switch (fn) {
    case FN_BAND_UP:   k4link_send("BN+;"); break;
    case FN_BAND_DN:   k4link_send("BN-;"); break;
    case FN_MODE_NEXT: k4link_send("MD+;"); break;
    case FN_MODE_PREV: k4link_send("MD-;"); break;
    case FN_SPLIT:     k4link_send("FT/;"); k4link_send("FT;"); break;
    case FN_SUB_RX:    k4link_send("SB/;"); k4link_send("SB;"); break;
    case FN_AF_MUTE:   k4link_send("AG/;"); k4link_send("AG;"); break;
    // Let the radio toggle its own state. A real K4 reports NR off as m=2, which isn't in the reference
    case FN_NB:  k4link_send("NB/;"); k4link_send("NB;"); break;
    case FN_NR:  k4link_send("NR/;"); k4link_send("NR;"); break;
    case FN_ANF: k4link_send("NA/;"); k4link_send("NA;"); break;
    case FN_RIT: snprintf(b, sizeof b, "RT%d;", !r->main.rit); k4link_send(b); k4link_send("RT;"); break;
    case FN_XIT: snprintf(b, sizeof b, "XT%d;", !r->main.xit); k4link_send(b); k4link_send("XT;"); break;
    case FN_STEP: step_idx = (step_idx + 1) % 4; break;
    case FN_RIT_CLEAR: k4link_send("RC;"); k4link_send("RO;"); break;
    case FN_CW_TX:
        g_settings.cw_tx = !keyer_tx(); keyer_set_tx(g_settings.cw_tx); settings_save();
        ui_popup("CW TX", g_settings.cw_tx ? "ON" : "OFF");
        break;
    case FN_SETTINGS:  ui_open_settings(); break;
    case FN_MODE_MENU: ui_open_mode_menu(); break;
    case FN_BAND_MENU: ui_open_band_menu(); break;
    default: break;
    }
}

int controls_fn_for_event(const input_event_t *ev) {
    if (ev->src <= SRC_KNOB_E) {
        const knob_map_t *m = &knobs[ev->src];
        return ev->type == EV_TURN ? m->turn : ev->type == EV_PUSH_TURN ? m->push_turn :
               ev->type == EV_SHORT ? m->press : m->hold;
    }
    if (ev->src == SRC_BTN2 && g_settings.ptt_enable) return FN_NONE;   // button 2 is PTT
    const button_map_t *m = &buttons[ev->src - SRC_BTN1];
    return ev->type == EV_SHORT ? m->press : ev->type == EV_LONG ? m->hold : FN_NONE;
}

void controls_handle(const input_event_t *ev) {
    int fn = controls_fn_for_event(ev);
    if (fn == FN_NONE) return;
    radio_t r; radio_get(&r);
    if (ev->type == EV_TURN || ev->type == EV_PUSH_TURN) {
        bool show = false;
        turn(fn, ev->delta, &r, &show);
        // Knob A-D turn values are on their panels. Popup anything else (push+turn, knob E).
        bool on_panel = ev->type == EV_TURN && ev->src <= SRC_KNOB_D;
        if (show && !on_panel) {
            radio_t r2; radio_get(&r2);
            char v[24]; controls_fn_value(fn, &r2, v, sizeof v);
            ui_popup(controls_fn_label(fn), v);
        }
    } else {
        press(fn, &r);
    }
}

static void set_vfo(radio_t *r, void *c) { uint32_t *p = c; if (p[0] == 0) r->vfo_a = p[1]; else r->vfo_b = p[1]; }

void controls_tick(void) {
    int64_t t = ms();
    for (int v = 0; v < 2; v++) {
        tune_t *tu = &tune[v];
        if (tu->pending && t - tu->t_send >= TUNE_SEND_MS) {
            char c[24]; snprintf(c, sizeof c, v ? "FB%011lu;" : "FA%011lu;", (unsigned long)tu->target);
            if (k4link_send(c)) { tu->t_send = t; tu->pending = false; uint32_t p[2] = { v, tu->target }; radio_update(set_vfo, p); }
        }
    }
}

void controls_fn_value(int fn, const radio_t *r, char *val, size_t vn) {
    if (r->link != LINK_UP) { snprintf(val, vn, "--"); return; }
    switch (fn) {
    case FN_AF_MAIN: snprintf(val, vn, "%d", r->main.af); break;
    case FN_AF_SUB:  snprintf(val, vn, "%d", r->sub.af); break;
    case FN_RF_MAIN: snprintf(val, vn, "-%d", r->main.rg); break;
    case FN_RF_SUB:  snprintf(val, vn, "-%d", r->sub.rg); break;
    case FN_POWER:
        if (r->pc_range == 'H') snprintf(val, vn, "%dW", r->pc);
        else if (r->pc_range == 'L') snprintf(val, vn, "%d.%dW", r->pc / 10, r->pc % 10);
        else snprintf(val, vn, "%dmW", r->pc);
        break;
    case FN_KEYER_SPEED: snprintf(val, vn, "%d", r->ks); break;
    case FN_BW_MAIN: snprintf(val, vn, "%d.%02d", r->main.bw_10hz / 100, r->main.bw_10hz % 100); break;
    case FN_BW_SUB:  snprintf(val, vn, "%d.%02d", r->sub.bw_10hz / 100, r->sub.bw_10hz % 100); break;
    case FN_SHIFT_MAIN: snprintf(val, vn, "%d", r->main.is_10hz * 10); break;
    case FN_MIC_GAIN: snprintf(val, vn, "%d", r->mg); break;
    case FN_COMP: snprintf(val, vn, "%d", r->cp); break;
    case FN_RIT_OFFSET: snprintf(val, vn, "%+d", r->main.ro_hz); break;
    case FN_NR_LEVEL: snprintf(val, vn, "%d", r->main.nr_level); break;
    case FN_VFO_B: snprintf(val, vn, "%lu.%03lu", (unsigned long)(r->vfo_b / 1000000), (unsigned long)(r->vfo_b / 1000 % 1000)); break;
    default: snprintf(val, vn, "--"); break;
    }
}

void controls_knob_text(int k, const radio_t *r, char *name, size_t nn, char *val, size_t vn) {
    int fn = knobs[k].turn, alt = knobs[k].push_turn;
    if (alt != FN_NONE && alt != fn) snprintf(name, nn, "%c %s / %s", 'A' + k, controls_fn_label(fn), controls_fn_label(alt));
    else snprintf(name, nn, "%c  %s", 'A' + k, controls_fn_label(fn));
    controls_fn_value(fn, r, val, vn);
}
