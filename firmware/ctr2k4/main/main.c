// CTR2-K4: Elecraft K4 controller firmware for the Lynovation CTR2-Max-5.
// Stage 1: board bring-up. Display, all inputs, WiFi and setup console.
// The radio values shown here are local placeholders until the K4 link (stage 2).
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "board.h"
#include "settings.h"
#include "display.h"
#include "inputs.h"
#include "net.h"
#include "ui.h"
#include "console_cmds.h"

static const char *TAG = "main";

static i2c_master_bus_handle_t i2c_init(void) {
    i2c_master_bus_config_t bc = {
        .i2c_port = I2C_NUM_0, .sda_io_num = PIN_I2C_SDA, .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &bus));
    return bus;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void app_main(void) {
    esp_log_level_set("wifi", ESP_LOG_WARN);
    settings_load();

    // Keep the speaker amplifier off until the sidetone exists (stage 4)
    gpio_set_direction(PIN_AMP_EN, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_AMP_EN, 1);

    i2c_master_bus_handle_t bus = i2c_init();
    display_init(bus, g_settings.lcd_invert, g_settings.lcd_bgr, g_settings.lcd_flip);
    display_set_backlight(g_settings.backlight);
    ui_init();
    inputs_init(bus);
    net_init();
    console_start();

    // Local stage-1 state, so every control does something visible
    uint32_t freq = 14074000;
    int af = 30, rf = 60, pwr = 50, bw = 2400;
    char b[48];
    ui_set_freq(freq);
    ui_set_knob(0, "A  AF", "30"); ui_set_knob(1, "B  RF", "60");
    ui_set_knob(2, "C  PWR", "50"); ui_set_knob(3, "D  BW", "2400");

    int tick = 0;
    for (;;) {
        input_event_t ev;
        if (inputs_get_event(&ev, 20)) {
            const char *src = inputs_src_name(ev.src);
            switch (ev.type) {
            case EV_TURN:
            case EV_PUSH_TURN: {
                int d = ev.delta, fast = ev.type == EV_PUSH_TURN;
                switch (ev.src) {
                case SRC_KNOB_A: af = clampi(af + d, 0, 60);   snprintf(b, sizeof b, "%d", af);  ui_set_knob(0, NULL, b); break;
                case SRC_KNOB_B: rf = clampi(rf + d, 0, 60);   snprintf(b, sizeof b, "%d", rf);  ui_set_knob(1, NULL, b); break;
                case SRC_KNOB_C: pwr = clampi(pwr + d, 0, 110); snprintf(b, sizeof b, "%d", pwr); ui_set_knob(2, NULL, b); break;
                case SRC_KNOB_D: bw = clampi(bw + d * (fast ? 500 : 50), 50, 5000); snprintf(b, sizeof b, "%d", bw); ui_set_knob(3, NULL, b); break;
                case SRC_KNOB_E: freq += d * (fast ? 1000 : 10); ui_set_freq(freq); break;
                }
                snprintf(b, sizeof b, "%s %s%+d", src, fast ? "push+turn " : "", d);
                ui_set_event(b);
                ESP_LOGI(TAG, "%s", b);
                break;
            }
            case EV_SHORT: snprintf(b, sizeof b, "%s short press", src); ui_set_event(b); ESP_LOGI(TAG, "%s", b); break;
            case EV_LONG:  snprintf(b, sizeof b, "%s long press", src);  ui_set_event(b); ESP_LOGI(TAG, "%s", b); break;
            }
        }
        ui_set_keys(inputs_key_state());
        if (++tick >= 25) {   // about every 500 ms
            tick = 0;
            net_status_t n = net_status();
            ui_set_net(n.connected, n.rssi, g_settings.k4_host[0] ? "K4 set" : "K4 --");
        }
    }
}
