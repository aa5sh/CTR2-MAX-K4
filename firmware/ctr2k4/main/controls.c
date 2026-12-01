#include "controls.h"
#include "k4link.h"
#include "settings.h"
#include <stdio.h>
#include <string.h>
#include "esp_timer.h"

#define TUNE_SEND_MS   50    // pace FA sets while turning
#define TUNE_QUIET_MS  400   // ignore the radio's FA echo this long after the last turn

static knob_map_t knobs[5] = {
    /* A */ { FN_AF_MAIN,  FN_AF_SUB,      FN_AF_MUTE, FN_SUB_RX },
    /* B */ { FN_RF_MAIN,  FN_RF_SUB,      FN_NR,      FN_NB },
    /* C */ { FN_POWER,    FN_KEYER_SPEED, FN_NONE,    FN_NONE },
    /* D */ { FN_BW_MAIN,  FN_SHIFT_MAIN,  FN_ANF,     FN_NONE },
    /* E */ { FN_VFO_A,    FN_VFO_A,       FN_STEP,    FN_RIT_CLEAR },
};
static button_map_t buttons[4] = {
    /* 1 */ { FN_BAND_UP,  FN_BAND_DN },
    /* 2 */ { FN_MODE_NEXT, FN_MODE_PREV },   // shares the KEY/PTT jack's ring
    /* 3 */ { FN_SPLIT,    FN_NONE },
    /* 4 */ { FN_SUB_RX,   FN_NONE },
};

static const char *LABELS[FN_COUNT] = {
    [FN_NONE] = "--", [FN_VFO_A] = "VFO A", [FN_AF_MAIN] = "AF", [FN_AF_SUB] = "AF Sub",
    [FN_RF_MAIN] = "RF", [FN_RF_SUB] = "RF Sub", [FN_POWER] = "PWR", [FN_KEYER_SPEED] = "WPM",
    [FN_BW_MAIN] = "BW", [FN_BW_SUB] = "BW Sub", [FN_SHIFT_MAIN] = "Shift", [FN_MIC_GAIN] = "Mic",
    [FN_COMP] = "Comp", [FN_BAND_UP] = "Band+", [FN_BAND_DN] = "Band-", [FN_MODE_NEXT] = "Mode+",
    [FN_MODE_PREV] = "Mode-", [FN_SPLIT] = "Split", [FN_SUB_RX] = "Sub RX", [FN_AF_MUTE] = "Mute",
    [FN_NB] = "NB", [FN_NR] = "NR", [FN_ANF] = "ANF", [FN_STEP] = "Step", [FN_RIT_CLEAR] = "RIT Clr",
};
const char *controls_fn_label(int fn) { return (fn >= 0 && fn < FN_COUNT && LABELS[fn]) ? LABELS[fn] : "?"; }
const knob_map_t *controls_knob_map(int k) { return &knobs[k]; }
const button_map_t *controls_button_map(int b) { return &buttons[b]; }

static const int STEPS[] = {1, 10, 100, 1000};
static int step_idx = 1;
int controls_step_hz(void) { return STEPS[step_idx]; }

// Local VFO A target while tuning
static uint32_t tune_target;
static bool tune_pending;
static int64_t t_last_turn, t_last_send;

static int64_t ms(void) { return esp_timer_get_time() / 1000; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void controls_init(void) {}

uint32_t controls_vfo_a(const radio_t *r) {
    if (tune_target && ms() - t_last_turn < TUNE_QUIET_MS) return tune_target;
    return r->vfo_a;
}

// Optimistic updates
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
    }
}
static void local(int fn, int v) { upd_t u = { fn, v }; radio_update(apply_upd, &u); }

static void turn(int fn, int d, const radio_t *r) {
    char c[32];
    int v = 0;
    switch (fn) {
    case FN_VFO_A: return;   // handled by the caller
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
    default: return;
    }
    if (k4link_send(c)) local(fn, v);
}

static void press(int fn, const radio_t *r) {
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
    case FN_STEP: step_idx = (step_idx + 1) % 4; break;
    case FN_RIT_CLEAR: k4link_send("RC;"); k4link_send("RO;"); break;
    default: break;
    }
}

void controls_handle(const input_event_t *ev) {
    radio_t r; radio_get(&r);
    int fn = FN_NONE;
    bool is_knob = ev->src <= SRC_KNOB_E;
    if (is_knob) {
        const knob_map_t *m = &knobs[ev->src];
        fn = ev->type == EV_TURN ? m->turn : ev->type == EV_PUSH_TURN ? m->push_turn :
             ev->type == EV_SHORT ? m->press : m->hold;
    } else {
        if (ev->src == SRC_BTN2 && g_settings.ptt_enable) return;   // button 2 is PTT
        const button_map_t *m = &buttons[ev->src - SRC_BTN1];
        fn = ev->type == EV_SHORT ? m->press : ev->type == EV_LONG ? m->hold : FN_NONE;
    }
    if (fn == FN_NONE) return;
    if (ev->type == EV_TURN || ev->type == EV_PUSH_TURN) {
        if (fn == FN_VFO_A) {
            if (r.link != LINK_UP || !r.vfo_a) return;
            int64_t t = ms();
            if (!tune_target || t - t_last_turn >= TUNE_QUIET_MS) tune_target = r.vfo_a;
            int step = STEPS[step_idx] * (ev->type == EV_PUSH_TURN ? 100 : 1);
            int64_t f = (int64_t)tune_target + (int64_t)ev->delta * step;
            if (step > 1) f = (f / step) * step;   // snap to the step grid
            tune_target = f < 100000 ? 100000 : f > 54000000 ? 54000000 : f;
            tune_pending = true;
            t_last_turn = t;
        } else {
            turn(fn, ev->delta, &r);
        }
    } else {
        press(fn, &r);
    }
}

static void set_vfo(radio_t *r, void *c) { r->vfo_a = *(uint32_t *)c; }

void controls_tick(void) {
    int64_t t = ms();
    if (tune_pending && t - t_last_send >= TUNE_SEND_MS) {
        char c[24]; snprintf(c, sizeof c, "FA%011lu;", (unsigned long)tune_target);
        if (k4link_send(c)) { t_last_send = t; tune_pending = false; radio_update(set_vfo, &tune_target); }
    }
}

void controls_knob_text(int k, const radio_t *r, char *name, size_t nn, char *val, size_t vn) {
    int fn = knobs[k].turn;
    snprintf(name, nn, "%c  %s", 'A' + k, controls_fn_label(fn));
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
    default: snprintf(val, vn, "--"); break;
    }
}
