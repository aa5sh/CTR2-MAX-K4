// Input scanning for the CTR2-Max.
// Knobs A-D and the paddle/key/PTT go through PCF8574A expanders (0x39, 0x3A),
// polled every 2 ms. Knob E uses the hardware PCNT. Buttons 1/3/4 and knob E's push are on GPIOs.
#include "inputs.h"
#include "board.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "inputs";
static QueueHandle_t q;
static i2c_master_dev_handle_t expA, expB;
static pcnt_unit_handle_t pcnt;
static volatile uint8_t key_state;

#define POLL_MS        2
#define DEBOUNCE_MS    6
#define LONG_MS        600

static const char *NAMES[SRC_COUNT] = {"Knob A","Knob B","Knob C","Knob D","Knob E","Btn 1","Btn 2","Btn 3","Btn 4"};
const char *inputs_src_name(int s) { return (s >= 0 && s < SRC_COUNT) ? NAMES[s] : "?"; }

// Switch state (knob pushes for A-E, then buttons 1-4)
typedef struct {
    bool raw, stable;
    uint8_t cnt;
    int64_t down_us;
    bool long_sent, turned;
} sw_t;
static sw_t sw[SRC_COUNT];

// Quadrature decoders for the detented knobs A-D
typedef struct { uint8_t prev; int8_t acc; } quad_t;
static quad_t quad[4];
static const int8_t QTAB[16] = {0,-1,1,0, 1,0,0,-1, -1,0,0,1, 0,1,-1,0};

static void post(uint8_t type, uint8_t src, int16_t delta) {
    input_event_t ev = { .type = type, .src = src, .delta = delta };
    xQueueSend(q, &ev, 0);
}

static void quad_update(int k, bool a, bool b) {
    uint8_t s = (a << 1) | b;   // electrical levels, with 1 = open. At rest (detent) s = 3.
    quad_t *d = &quad[k];
    if (s == d->prev) return;
    d->acc += QTAB[(d->prev << 2) | s];
    d->prev = s;
    if (s == 3) {
        int step = d->acc >= 2 ? 1 : d->acc <= -2 ? -1 : 0;
        d->acc = 0;
        if (step) {
            bool held = sw[k].stable;
            if (held) sw[k].turned = true;
            post(held ? EV_PUSH_TURN : EV_TURN, k, step);
        }
    }
}

static void sw_update(int src, bool pressed, int64_t now) {
    sw_t *s = &sw[src];
    if (pressed != s->raw) { s->raw = pressed; s->cnt = 0; return; }
    if (s->stable == s->raw) {
        if (s->stable && !s->long_sent && !s->turned && (now - s->down_us) / 1000 >= LONG_MS) {
            s->long_sent = true;
            post(EV_LONG, src, 0);
        }
        return;
    }
    if (++s->cnt * POLL_MS < DEBOUNCE_MS) return;
    s->stable = s->raw;
    if (s->stable) { s->down_us = now; s->long_sent = false; s->turned = false; }
    else if (!s->long_sent && !s->turned) post(EV_SHORT, src, 0);
}

static void knob_e_poll(void) {
    static int last;
    int c = 0;
    pcnt_unit_get_count(pcnt, &c);
    int d = c - last;
    if (d) {
        bool held = sw[SRC_KNOB_E].stable;
        if (held) sw[SRC_KNOB_E].turned = true;
        post(held ? EV_PUSH_TURN : EV_TURN, SRC_KNOB_E, d);
    }
    last = c;
    if (c > 20000 || c < -20000) { pcnt_unit_clear_count(pcnt); last = 0; }
}

static void scan_task(void *arg) {
    uint8_t a = 0xFF, b = 0xFF;
    int tick = 0;
    for (;;) {
        int64_t now = esp_timer_get_time();
        uint8_t v;
        if (i2c_master_receive(expA, &v, 1, 5) == ESP_OK) a = v;
        if (i2c_master_receive(expB, &v, 1, 5) == ESP_OK) b = v;
        #define XB(x, n) (((x) >> (n)) & 1)
        quad_update(0, XB(a, EXPA_KNOB_A_1), XB(a, EXPA_KNOB_A_2));
        quad_update(1, XB(a, EXPA_KNOB_B_1), XB(a, EXPA_KNOB_B_2));
        quad_update(2, XB(b, EXPB_KNOB_C_1), XB(b, EXPB_KNOB_C_2));
        quad_update(3, XB(b, EXPB_KNOB_D_1), XB(b, EXPB_KNOB_D_2));
        sw_update(SRC_KNOB_A, !XB(a, EXPA_KNOB_A_SW), now);
        sw_update(SRC_KNOB_B, !XB(a, EXPA_KNOB_B_SW), now);
        sw_update(SRC_KNOB_C, !XB(b, EXPB_KNOB_C_SW), now);
        sw_update(SRC_KNOB_D, !XB(b, EXPB_KNOB_D_SW), now);
        sw_update(SRC_KNOB_E, !gpio_get_level(PIN_KNOB_E_SW), now);
        sw_update(SRC_BTN1, !gpio_get_level(PIN_BTN1), now);
        sw_update(SRC_BTN2, !XB(b, EXPB_PTT), now);
        sw_update(SRC_BTN3, !gpio_get_level(PIN_BTN3), now);
        sw_update(SRC_BTN4, !gpio_get_level(PIN_BTN4), now);
        key_state = (!XB(a, EXPA_DIT) ? KEYIN_DIT : 0) | (!XB(a, EXPA_DAH) ? KEYIN_DAH : 0) |
                    (!XB(b, EXPB_KEY) ? KEYIN_KEY : 0) | (!XB(b, EXPB_PTT) ? KEYIN_PTT : 0);
        if (++tick >= 5) { tick = 0; knob_e_poll(); }   // every 10 ms
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

static void pcnt_setup(void) {
    pcnt_unit_config_t uc = { .low_limit = -30000, .high_limit = 30000 };
    ESP_ERROR_CHECK(pcnt_new_unit(&uc, &pcnt));
    pcnt_glitch_filter_config_t fc = { .max_glitch_ns = 1000 };
    pcnt_unit_set_glitch_filter(pcnt, &fc);
    pcnt_chan_config_t ca = { .edge_gpio_num = PIN_KNOB_E_A, .level_gpio_num = PIN_KNOB_E_B };
    pcnt_chan_config_t cb = { .edge_gpio_num = PIN_KNOB_E_B, .level_gpio_num = PIN_KNOB_E_A };
    pcnt_channel_handle_t cha, chb;
    ESP_ERROR_CHECK(pcnt_new_channel(pcnt, &ca, &cha));
    ESP_ERROR_CHECK(pcnt_new_channel(pcnt, &cb, &chb));
    pcnt_channel_set_edge_action(cha, PCNT_CHANNEL_EDGE_ACTION_DECREASE, PCNT_CHANNEL_EDGE_ACTION_INCREASE);
    pcnt_channel_set_level_action(cha, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
    pcnt_channel_set_edge_action(chb, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE);
    pcnt_channel_set_level_action(chb, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
    pcnt_unit_enable(pcnt);
    pcnt_unit_clear_count(pcnt);
    pcnt_unit_start(pcnt);
}

void inputs_init(i2c_master_bus_handle_t bus) {
    q = xQueueCreate(64, sizeof(input_event_t));
    gpio_config_t gc = {
        .pin_bit_mask = (1ULL << PIN_KNOB_E_A) | (1ULL << PIN_KNOB_E_B) | (1ULL << PIN_KNOB_E_SW) |
                        (1ULL << PIN_BTN1) | (1ULL << PIN_BTN3) | (1ULL << PIN_BTN4),
        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&gc);
    pcnt_setup();

    i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .scl_speed_hz = 100000 };
    dc.device_address = I2C_ADDR_EXP_A; ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &expA));
    dc.device_address = I2C_ADDR_EXP_B; ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &expB));
    // Seed each decoder with the current state so the first poll doesn't produce a false step.
    for (int k = 0; k < 4; k++) quad[k].prev = 3;

    xTaskCreatePinnedToCore(scan_task, "inputs", 4096, NULL, 10, NULL, 1);
    ESP_LOGI(TAG, "inputs running");
}

bool inputs_get_event(input_event_t *ev, uint32_t timeout_ms) {
    return xQueueReceive(q, ev, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

uint8_t inputs_key_state(void) { return key_state; }
