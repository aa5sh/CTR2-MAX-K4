// Radio state model, kept in step with the K4 by k4link (the RDY dump, pushes and polls).
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef enum { LINK_OFF, LINK_NO_WIFI, LINK_CONNECTING, LINK_AUTH, LINK_UP, LINK_BAD_PASSWORD, LINK_LOST } link_state_t;

typedef struct {
    int mode;          // MD digit: 1 LSB 2 USB 3 CW 4 FM 5 AM 6 DATA 7 CW-R 9 DATA-R
    int bw_10hz;       // BW, in 10 Hz units
    int is_10hz;       // IF centre pitch
    int af;            // AG 0-60
    int rg;            // RG attenuation, 0-60 dB
    int smh_dbm;       // high-resolution S-meter, in dBm
    int sm;            // S-meter, 0-42
    int agc;           // GT
    bool nb, nr, na;
    int nr_level;
    bool rit, xit;     // xit only meaningful on main
    int ro_hz;
} rx_state_t;

typedef struct {
    uint32_t seq;             // bumped on every change, so the UI can skip redraws
    link_state_t link;
    char link_text[32];
    uint32_t vfo_a, vfo_b;
    rx_state_t main, sub;
    bool sub_on, split, tx;
    int pc;                   // PC value
    char pc_range;            // L (0.1 W units), H (watts) or X
    int ks;                   // keyer speed, WPM
    int cw_pitch;             // CW sidetone pitch, Hz (0 = unknown)
    char kp_mode;             // keyer: 'A' or 'B' (0 = unknown)
    bool kp_reverse;          // paddles reversed
    int kp_weight;            // keying weight, 90-125 (100 = normal)
    int cp;                   // compression
    int mg;                   // mic gain
    int band;                 // BN, main
    int vt;                   // VFO tuning step index (VT)
    // TX meters (TM)
    int tm_alc, tm_cmp, tm_fwd, tm_swr10;
    char err_text[48];
} radio_t;

void radio_init(void);
// Thread-safe snapshot copy
void radio_get(radio_t *out);
// Apply one CAT response (without the ';'). Called from the link task.
void radio_apply(const char *cmd);
void radio_set_link(link_state_t s, const char *text);
// Optimistic local updates so the UI responds before the radio echoes
void radio_update(void (*fn)(radio_t *r, void *ctx), void *ctx);

const char *radio_mode_name(int mode);
const char *radio_band_name(int band);
