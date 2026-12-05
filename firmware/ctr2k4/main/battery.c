// Internal LiPo voltage on GPIO9 (ADC1 channel 8) of the ES3C28P display board.
#include "battery.h"
#include "board.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>

static const char *TAG = "battery";

// Battery-to-pin divider ratio x1000. The ES3C28P uses two equal resistors (1/2).
#define BAT_DIV_X1000     2000
#define BAT_LOW_MV        3550   // low warning on (about 5%)
#define BAT_LOW_CLEAR_MV  3650   // low warning off
// With the battery switch off the charger has nothing to charge and its output cycles: a sawtooth of
// about 70 mV at the pin, period about 50 ms (block-median range 22-36 mV). A connected cell holds the pin
// flat apart from isolated ADC spikes (block-median range 2-4 mV).
// So presence is judged from the spread of a 40 ms window, not from the voltage.
#define WINDOW_N          40     // samples per window, 1 ms apart
#define WINDOW_MS         500    // one window every half second
// Block-median range at the pin, with hysteresis. Measured: connected 2-13 mV, switched off 22-36 mV.
#define RIPPLE_ABSENT_MV  16     // above this = no battery
#define RIPPLE_PRESENT_MV 10     // below this = battery connected
#define DEBOUNCE          3      // windows in a row before presence changes

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_chan;
static bool s_ok;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static battery_t s_bat;
static int s_filt;   // filtered battery mV x16, 0 = not started

// Resting voltage to state of charge for a 1S LiPo
static const struct { int mv, pct; } CURVE[] = {
    {4200, 100}, {4150, 95}, {4110, 90}, {4080, 85}, {4020, 80}, {3980, 75}, {3950, 70},
    {3910, 65}, {3870, 60}, {3850, 55}, {3840, 50}, {3820, 45}, {3800, 40}, {3790, 35},
    {3770, 30}, {3750, 25}, {3730, 20}, {3710, 15}, {3690, 10}, {3610, 5}, {3300, 0},
};

static int mv_to_pct(int mv) {
    const int n = sizeof CURVE / sizeof CURVE[0];
    if (mv >= CURVE[0].mv) return 100;
    if (mv <= CURVE[n - 1].mv) return 0;
    for (int i = 1; i < n; i++) {
        if (mv >= CURVE[i].mv)
            return CURVE[i].pct + (mv - CURVE[i].mv) * (CURVE[i - 1].pct - CURVE[i].pct) / (CURVE[i - 1].mv - CURVE[i].mv);
    }
    return 0;
}

// One calibrated read in pin mV; false if the ADC returned an error or an obvious dropout (0)
static bool read_pin_mv(int *mv, int *raw_out) {
    int raw = 0;
    if (adc_oneshot_read(s_adc, s_chan, &raw) != ESP_OK || raw == 0) return false;
    if (!s_cali || adc_cali_raw_to_voltage(s_cali, raw, mv) != ESP_OK) *mv = raw * 3100 / 4095;
    if (raw_out) *raw_out = raw;
    return true;
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static void window(void) {
    static int v[WINDOW_N];
    static bool present;
    static int flip_count;
    static bool first = true;
    int n = 0, raw = 0;
    for (int i = 0; i < WINDOW_N; i++) {
        if (read_pin_mv(&v[n], &raw)) n++;
        vTaskDelay(1);
    }
    if (n < WINDOW_N / 2) return;   // too many dropouts, skip this window
    // Ripple: medians of consecutive 5-sample blocks (in time order) remove isolated ADC spikes but
    // keep the slow sawtooth; their range is the ripple.
    int bmin = 1 << 30, bmax = 0;
    for (int i = 0; i + 5 <= n; i += 5) {
        int b[5];
        for (int j = 0; j < 5; j++) b[j] = v[i + j];
        qsort(b, 5, sizeof b[0], cmp_int);
        if (b[2] < bmin) bmin = b[2];
        if (b[2] > bmax) bmax = b[2];
    }
    int ripple = bmax - bmin;
    qsort(v, n, sizeof v[0], cmp_int);
    int med = v[n / 2];

    bool looks_present = present ? ripple <= RIPPLE_ABSENT_MV : ripple < RIPPLE_PRESENT_MV;
    if (first) { present = ripple < (RIPPLE_ABSENT_MV + RIPPLE_PRESENT_MV) / 2; first = false; }
    else if (looks_present != present) { if (++flip_count >= DEBOUNCE) { present = looks_present; flip_count = 0; s_filt = 0; } }
    else flip_count = 0;

    int mv = med * BAT_DIV_X1000 / 1000;
    // Slow IIR (time constant about 8 s); restart it when presence changes
    if (!s_filt) s_filt = mv * 16;
    else s_filt += mv - s_filt / 16;
    int f = s_filt / 16;

    portENTER_CRITICAL(&s_lock);
    s_bat.raw = raw;
    s_bat.pin_mv = med;
    s_bat.ripple_mv = ripple;
    s_bat.mv = f;
    s_bat.present = present;
    s_bat.pct = present ? mv_to_pct(f) : 0;
    if (!present) s_bat.low = false;
    else if (f < BAT_LOW_MV) s_bat.low = true;
    else if (f > BAT_LOW_CLEAR_MV) s_bat.low = false;
    s_bat.valid = true;
    portEXIT_CRITICAL(&s_lock);
}

static void battery_task(void *arg) {
    for (;;) { window(); vTaskDelay(pdMS_TO_TICKS(WINDOW_MS)); }
}

void battery_init(void) {
    adc_unit_t unit;
    if (adc_oneshot_io_to_channel(PIN_BAT_ADC, &unit, &s_chan) != ESP_OK) { ESP_LOGE(TAG, "GPIO%d is not an ADC pin", PIN_BAT_ADC); return; }
    adc_oneshot_unit_init_cfg_t uc = { .unit_id = unit };
    if (adc_oneshot_new_unit(&uc, &s_adc) != ESP_OK) { ESP_LOGE(TAG, "ADC unit init failed"); return; }
    adc_oneshot_chan_cfg_t cc = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    adc_oneshot_config_channel(s_adc, s_chan, &cc);
    adc_cali_curve_fitting_config_t cf = { .unit_id = unit, .chan = s_chan, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    if (adc_cali_create_scheme_curve_fitting(&cf, &s_cali) != ESP_OK) { s_cali = NULL; ESP_LOGW(TAG, "no ADC calibration, readings are approximate"); }
    s_ok = true;
    xTaskCreate(battery_task, "battery", 3072, NULL, 1, NULL);
}

void battery_scan(int n, int us_gap, int *min_mv, int *max_mv, int *mean_mv, int *trace, int trace_n) {
    int mn = 1 << 30, mx = 0, cnt = 0; long sum = 0;
    *min_mv = *max_mv = *mean_mv = 0;
    if (!s_ok) return;
    for (int i = 0; i < n; i++) {
        int mv = 0;
        bool ok = read_pin_mv(&mv, NULL);
        if (i < trace_n) trace[i] = ok ? mv : -1;
        if (ok) { if (mv < mn) mn = mv; if (mv > mx) mx = mv; sum += mv; cnt++; }
        if (us_gap) esp_rom_delay_us(us_gap);
    }
    if (cnt) { *min_mv = mn; *max_mv = mx; *mean_mv = sum / cnt; }
}

battery_t battery_get(void) {
    portENTER_CRITICAL(&s_lock);
    battery_t b = s_bat;
    portEXIT_CRITICAL(&s_lock);
    return b;
}
