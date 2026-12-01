// CW keying and PTT default to on (saved setting: cw tx 0|1, ptt 0|1).
// Keyer timing runs on core 1 with a 1 ms tick. Paddle state comes from the input scanner (2 ms polls).
//
// Keying the K4: each element is sent as it starts, using the K4's remote-key stream:
//   KZ.;  dit     KZ-;  dah     KZDnnnn; key down for n ms     KZUnnnn; key up for n ms
// The radio times dits and dahs itself at its KS speed, after its KZL initial delay. WiFi jitter
// therefore moves when an element starts, but never changes its length. The local keyer uses the
// same WPM (read from the radio), so the local sidetone matches what goes out.
#include "keyer.h"
#include "inputs.h"
#include "sidetone.h"
#include "radio.h"
#include "k4link.h"
#include "settings.h"
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "keyer";
static volatile bool tx_on;
static unsigned n_elements, n_dropped;

void keyer_set_tx(bool on) { tx_on = on; ESP_LOGI(TAG, "CW keying to K4 %s", on ? "ENABLED" : "disabled"); }
bool keyer_tx(void) { return tx_on; }
void keyer_stats(unsigned *e, unsigned *d) { *e = n_elements; *d = n_dropped; }

static int64_t ms(void) { return esp_timer_get_time() / 1000; }

static void send_kz(const char *s) {
    if (!tx_on) return;
    n_elements++;
    if (!k4link_send(s)) n_dropped++;
}

typedef enum { K_IDLE, K_MARK, K_SPACE } kstate_t;

static void keyer_task(void *arg) {
    kstate_t st = K_IDLE;
    int64_t t_end = 0;           // end of the current mark or space
    char cur = 0, last = 0;      // '.' or '-'
    bool dit_mem = false, dah_mem = false;
    int wpm = 20, weight = 100;
    bool mode_b = g_settings.cw_mode_b, reverse = g_settings.cw_reverse;
    int64_t t_wpm = 0;
    // straight key
    bool sk_down = false;
    int64_t sk_t = 0, sk_last_up = 0;
    bool sk_have_up = false;
    // PTT
    bool ptt_down = false;
    int64_t ptt_t = 0;

    for (;;) {
        int64_t t = ms();
        if (t - t_wpm > 200) {
            t_wpm = t;
            radio_t r; radio_get(&r);
            if (r.ks >= 8 && r.ks <= 100) wpm = r.ks;
            // Follow the radio's keyer settings when known; local settings are the fallback
            if (r.link == LINK_UP && r.kp_mode) {
                mode_b = r.kp_mode == 'B'; reverse = r.kp_reverse;
                if (r.kp_weight >= 90 && r.kp_weight <= 125) weight = r.kp_weight;
            } else { mode_b = g_settings.cw_mode_b; reverse = g_settings.cw_reverse; weight = 100; }
            sidetone_set(r.link == LINK_UP && r.cw_pitch ? r.cw_pitch : g_settings.cw_tone, g_settings.cw_vol);
            if (r.link != LINK_UP && ptt_down) { ptt_down = false; }
        }
        int unit = 1200 / wpm;
        uint8_t k = inputs_key_state();
        bool dit = k & (reverse ? KEYIN_DAH : KEYIN_DIT);
        bool dah = k & (reverse ? KEYIN_DIT : KEYIN_DAH);
        // Weight lengthens the mark and shortens the following space, keeping the rhythm
        int wextra = unit * (weight - 100) / 100;

        // Iambic keyer
        switch (st) {
        case K_IDLE:
            if (dit || dah) {
                cur = (dit && dah) ? (last == '.' ? '-' : '.') : (dit ? '.' : '-');
                goto start;
            }
            break;
        case K_MARK:
        case K_SPACE:
            // Latch the opposite paddle during the element and its space (iambic memory)
            if (cur == '.' && dah) dah_mem = true;
            if (cur == '-' && dit) dit_mem = true;
            if (t < t_end) break;
            if (st == K_MARK) {
                sidetone_key(false);
                st = K_SPACE; t_end = t + unit - wextra;
                break;
            }
            // end of the space: choose the next element
            // Iambic B uses the latched memory. Iambic A only looks at what is held now.
            last = cur;
            if (!mode_b) dit_mem = dah_mem = false;
            if (last == '.' && (dah_mem || dah)) { cur = '-'; goto start; }
            if (last == '-' && (dit_mem || dit)) { cur = '.'; goto start; }
            if (last == '.' && dit) { cur = '.'; goto start; }
            if (last == '-' && dah) { cur = '-'; goto start; }
            st = K_IDLE;
            break;
        start:
            dit_mem = dah_mem = false;
            st = K_MARK;
            t_end = t + (cur == '.' ? unit : 3 * unit) + wextra;
            sidetone_key(true);
            send_kz(cur == '.' ? "KZ.;" : "KZ-;");
            break;
        }

        // Straight key (KEY/PTT jack tip): send the measured down/up times
        bool sk = k & KEYIN_KEY;
        if (sk != sk_down) {
            char b[16];
            if (sk) {
                if (sk_have_up && t - sk_last_up <= 2500) { snprintf(b, sizeof b, "KZU%04d;", (int)(t - sk_last_up)); send_kz(b); }
                sk_t = t;
                if (st == K_IDLE) sidetone_key(true);
            } else {
                snprintf(b, sizeof b, "KZD%04d;", (int)(t - sk_t)); send_kz(b);
                sk_last_up = t; sk_have_up = true;
                if (st == K_IDLE) sidetone_key(false);
            }
            sk_down = sk;
        } else if (sk && t - sk_t >= 2500) {   // a long hold: send it in 2.5 s pieces
            send_kz("KZD2500;");
            sk_t = t;
        }

        // PTT (KEY/PTT jack ring, also pushbutton 2) when enabled
        if (g_settings.ptt_enable && (tx_on || ptt_down)) {
            bool p = k & KEYIN_PTT;
            if (p && !ptt_down) { ptt_down = true; ptt_t = t; k4link_send("TX;"); }
            else if (!p && ptt_down) { ptt_down = false; k4link_send("RX;"); }
            else if (p && ptt_down && t - ptt_t > 180000) { k4link_send("RX;"); }   // 3 min safety
        }
        vTaskDelay(1);
    }
}

void keyer_init(void) {
    sidetone_set(g_settings.cw_tone, g_settings.cw_vol);
    tx_on = g_settings.cw_tx;
    xTaskCreatePinnedToCore(keyer_task, "keyer", 4096, NULL, 11, NULL, 1);
}
