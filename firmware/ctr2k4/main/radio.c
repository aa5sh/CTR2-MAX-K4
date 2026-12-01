#include "radio.h"
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static radio_t R;
static SemaphoreHandle_t mtx;

void radio_init(void) {
    mtx = xSemaphoreCreateMutex();
    memset(&R, 0, sizeof R);
    R.main.mode = R.sub.mode = 2;
    R.main.smh_dbm = R.sub.smh_dbm = -127;
    R.pc_range = 'H';
    R.band = -1;
}

void radio_get(radio_t *out) {
    xSemaphoreTake(mtx, portMAX_DELAY); *out = R; xSemaphoreGive(mtx);
}

void radio_update(void (*fn)(radio_t *r, void *ctx), void *ctx) {
    xSemaphoreTake(mtx, portMAX_DELAY); fn(&R, ctx); R.seq++; xSemaphoreGive(mtx);
}

void radio_set_link(link_state_t s, const char *text) {
    xSemaphoreTake(mtx, portMAX_DELAY);
    R.link = s;
    strlcpy(R.link_text, text ? text : "", sizeof R.link_text);
    if (s != LINK_UP) R.tx = false;
    R.seq++;
    xSemaphoreGive(mtx);
}

static const char *MODES[10] = {"?", "LSB", "USB", "CW", "FM", "AM", "DATA", "CW-R", "?", "DATA-R"};
const char *radio_mode_name(int m) { return (m >= 0 && m <= 9) ? MODES[m] : "?"; }
static const char *BANDS[] = {"160m","80m","60m","40m","30m","20m","17m","15m","12m","10m","6m"};
const char *radio_band_name(int b) { return (b >= 0 && b <= 10) ? BANDS[b] : (b >= 16 && b <= 25 ? "XVTR" : "--"); }

// Parse an optionally signed integer. *ok is false if no digits.
static long num(const char *s, bool *ok) {
    while (*s == ' ') s++;
    char *e; long v = strtol(s, &e, 10);
    *ok = e != s;
    return v;
}

static bool pre(const char **c, const char *p) {
    size_t n = strlen(p);
    if (strncmp(*c, p, n)) return false;
    *c += n;
    return true;
}

// Apply an RX-scoped response. c points past the 2-3 letter mnemonic and any '$'.
static bool apply_rx(rx_state_t *rx, const char *mn, const char *c) {
    bool ok;
    long v;
    if (!strcmp(mn, "MD"))  { v = num(c, &ok); if (ok) rx->mode = v; return ok; }
    if (!strcmp(mn, "BW"))  { v = num(c, &ok); if (ok) rx->bw_10hz = v; return ok; }
    if (!strcmp(mn, "IS"))  { v = num(c, &ok); if (ok) rx->is_10hz = v; return ok; }
    if (!strcmp(mn, "AG"))  { v = num(c, &ok); if (ok) rx->af = v; return ok; }
    if (!strcmp(mn, "RG"))  { v = num(c, &ok); if (ok) rx->rg = labs(v); return ok; }
    if (!strcmp(mn, "SMH")) { v = num(c, &ok); if (ok) rx->smh_dbm = v; return ok; }
    if (!strcmp(mn, "SM"))  { v = num(c, &ok); if (ok) rx->sm = v; return ok; }
    if (!strcmp(mn, "GT"))  { v = num(c, &ok); if (ok) rx->agc = v; return ok; }
    if (!strcmp(mn, "NA"))  { rx->na = c[0] == '1'; return true; }
    if (!strcmp(mn, "RT"))  { rx->rit = c[0] == '1'; return true; }
    if (!strcmp(mn, "RO"))  { v = num(c, &ok); if (ok) rx->ro_hz = v; return ok; }
    if (!strcmp(mn, "NB"))  { size_t n = strlen(c); rx->nb = n == 1 ? c[0] == '1' : (n >= 3 && c[2] == '1'); return true; }
    if (!strcmp(mn, "NR"))  { if (strlen(c) >= 3) { rx->nr_level = (c[0]-'0')*10 + (c[1]-'0'); rx->nr = c[2] == '1'; }   /* seen on a K4: m=1 on, m=2 off */ return true; }
    return false;
}

void radio_apply(const char *c) {
    bool ok; long v;
    xSemaphoreTake(mtx, portMAX_DELAY);
    const char *p = c;
    bool changed = true;
    if (pre(&p, "FA")) { v = num(p, &ok); if (ok) R.vfo_a = v; }
    else if (pre(&p, "FB")) { v = num(p, &ok); if (ok) R.vfo_b = v; }
    else if (pre(&p, "IF")) {
        // IF: frequency 0-10, RIT/XIT sign at 16, RIT on 21, XIT on 22, TX 26, mode 27
        if (strlen(p) >= 28) {
            char f[12]; memcpy(f, p, 11); f[11] = 0;
            R.vfo_a = strtoul(f, NULL, 10);
            R.main.rit = p[21] == '1'; R.main.xit = p[22] == '1';
            R.tx = p[26] == '1';
            if (isdigit((unsigned char)p[27])) R.main.mode = p[27] - '0';
        }
    }
    else if (pre(&p, "TQ")) R.tx = p[0] == '1';
    else if (!strcmp(c, "TX")) R.tx = true;
    else if (!strcmp(c, "RX")) R.tx = false;
    else if (pre(&p, "FT")) R.split = p[0] == '1';
    else if (pre(&p, "SB")) R.sub_on = p[0] == '1';
    else if (pre(&p, "XT")) R.main.xit = p[0] == '1';
    else if (pre(&p, "KS")) { v = num(p, &ok); if (ok) R.ks = v; }
    else if (pre(&p, "CW") && isdigit((unsigned char)p[0])) { v = num(p, &ok); if (ok) R.cw_pitch = v * 10; }
    else if (pre(&p, "KP") && strlen(p) >= 5) {   // KPionnn: iambic A/B, paddles N/R, weight
        R.kp_mode = p[0]; R.kp_reverse = p[1] == 'R'; R.kp_weight = atoi(p + 2);
    }
    else if (pre(&p, "CP")) { v = num(p, &ok); if (ok) R.cp = v; }
    else if (pre(&p, "MG")) { v = num(p, &ok); if (ok) R.mg = v; }
    else if (pre(&p, "VT") && *p != '$') { if (isdigit((unsigned char)p[0])) R.vt = p[0] - '0'; }
    else if (pre(&p, "BN") && *p != '$') { v = num(p, &ok); if (ok) R.band = v; }
    else if (pre(&p, "PC")) {
        size_t n = strlen(p);
        char r = 'L';
        if (n && isalpha((unsigned char)p[n - 1])) r = p[n - 1];
        v = num(p, &ok);
        if (ok) { R.pc = v; R.pc_range = r; }
    }
    else if (pre(&p, "TM")) {
        if (strlen(p) >= 12) {
            char t[4] = {0};
            memcpy(t, p, 3);     R.tm_alc = atoi(t);
            memcpy(t, p + 3, 3); R.tm_cmp = atoi(t);
            memcpy(t, p + 6, 3); R.tm_fwd = atoi(t);
            memcpy(t, p + 9, 3); R.tm_swr10 = atoi(t);
        }
    }
    else if (pre(&p, "ER") && strchr(p, ':')) strlcpy(R.err_text, strchr(p, ':') + 1, sizeof R.err_text);
    else {
        // RX-scoped: mnemonic (2-3 letters), optional '$' for the sub receiver
        static const char *MN[] = {"SMH", "MD", "BW", "IS", "AG", "RG", "SM", "GT", "NA", "RT", "RO", "NB", "NR"};
        changed = false;
        for (size_t i = 0; i < sizeof MN / sizeof MN[0]; i++) {
            size_t n = strlen(MN[i]);
            if (strncmp(c, MN[i], n)) continue;
            const char *q = c + n;
            bool sub = *q == '$';
            if (sub) q++;
            changed = apply_rx(sub ? &R.sub : &R.main, MN[i], q);
            break;
        }
    }
    if (changed) R.seq++;
    xSemaphoreGive(mtx);
}
