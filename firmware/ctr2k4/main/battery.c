// Internal LiPo voltage on GPIO9 (ADC1 channel 8) of the ES3C28P display board.
#include "battery.h"
#include "board.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "battery";

// Battery-to-pin divider ratio x1000. The ES3C28P uses two equal resistors (1/2).
#define BAT_DIV_X1000     2000
#define BAT_PRESENT_MV    2800   // below this the battery is switched off or missing
#define BAT_LOW_MV        3550   // low warning on (about 5%)
#define BAT_LOW_CLEAR_MV  3650   // low warning off
#define SAMPLE_MS         500
#define OVERSAMPLE        16

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_chan;
static bool s_ok;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static battery_t s_bat;
static int s_filt;   // filtered mV x16, 0 = not started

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
    battery_tick();
}

void battery_tick(void) {
    static int64_t last;
    if (!s_ok) return;
    int64_t now = esp_timer_get_time() / 1000;
    if (last && now - last < SAMPLE_MS) return;
    last = now;

    int sum = 0;
    for (int i = 0; i < OVERSAMPLE; i++) { int v = 0; adc_oneshot_read(s_adc, s_chan, &v); sum += v; }
    int raw = sum / OVERSAMPLE;
    int pin_mv;
    if (!s_cali || adc_cali_raw_to_voltage(s_cali, raw, &pin_mv) != ESP_OK) pin_mv = raw * 3100 / 4095;
    int mv = pin_mv * BAT_DIV_X1000 / 1000;

    // Smooth with a slow IIR (time constant about 8 s), but jump when the switch flips
    int cur = s_filt / 16;
    if (!s_filt || (mv < BAT_PRESENT_MV) != (cur < BAT_PRESENT_MV)) s_filt = mv * 16;
    else s_filt += mv - cur;
    int f = s_filt / 16;

    portENTER_CRITICAL(&s_lock);
    s_bat.raw = raw;
    s_bat.pin_mv = pin_mv;
    s_bat.mv = f;
    s_bat.present = f >= BAT_PRESENT_MV;
    s_bat.pct = s_bat.present ? mv_to_pct(f) : 0;
    if (!s_bat.present) s_bat.low = false;
    else if (f < BAT_LOW_MV) s_bat.low = true;
    else if (f > BAT_LOW_CLEAR_MV) s_bat.low = false;
    portEXIT_CRITICAL(&s_lock);
}

battery_t battery_get(void) {
    portENTER_CRITICAL(&s_lock);
    battery_t b = s_bat;
    portEXIT_CRITICAL(&s_lock);
    return b;
}
