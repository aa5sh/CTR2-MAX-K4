// CTR2-K4: Elecraft K4 controller firmware for the Lynovation CTR2-Max-5.
// Stage 2: live link to the K4's remote server (port 9205) with assignable controls.
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "board.h"
#include "settings.h"
#include "display.h"
#include "inputs.h"
#include "net.h"
#include "radio.h"
#include "k4link.h"
#include "controls.h"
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

static void describe(const input_event_t *ev, char *b, size_t n) {
    const char *src = inputs_src_name(ev->src);
    int fn = FN_NONE;
    if (ev->src <= SRC_KNOB_E) {
        const knob_map_t *m = controls_knob_map(ev->src);
        fn = ev->type == EV_TURN ? m->turn : ev->type == EV_PUSH_TURN ? m->push_turn : ev->type == EV_SHORT ? m->press : m->hold;
    } else {
        const button_map_t *m = controls_button_map(ev->src - SRC_BTN1);
        fn = ev->type == EV_SHORT ? m->press : m->hold;
    }
    const char *kind = ev->type == EV_TURN ? "" : ev->type == EV_PUSH_TURN ? "push+turn " :
                       ev->type == EV_SHORT ? "press " : "hold ";
    snprintf(b, n, "%s %s-> %s", src, kind, controls_fn_label(fn));
}

void app_main(void) {
    esp_log_level_set("wifi", ESP_LOG_WARN);
    settings_load();

    // Keep the speaker amplifier off until the sidetone exists (stage 4)
    gpio_set_direction(PIN_AMP_EN, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_AMP_EN, 1);

    radio_init();
    i2c_master_bus_handle_t bus = i2c_init();
    display_init(bus, g_settings.lcd_invert, g_settings.lcd_bgr, g_settings.lcd_flip);
    display_set_backlight(g_settings.backlight);
    ui_init();
    inputs_init(bus);
    controls_init();
    net_init();
    k4link_start();
    console_start();

    int64_t t_render = 0;
    char b[64];
    for (;;) {
        input_event_t ev;
        while (inputs_get_event(&ev, 0)) {
            controls_handle(&ev);
            describe(&ev, b, sizeof b);
            ui_set_event(b);
            ESP_LOGD(TAG, "%s", b);
        }
        controls_tick();
        ui_set_keys(inputs_key_state());
        int64_t t = esp_timer_get_time() / 1000;
        if (t - t_render >= 50) {   // 20 fps
            t_render = t;
            radio_t r; radio_get(&r);
            net_status_t n = net_status();
            ui_render(&r, controls_vfo_a(&r), controls_step_hz(), n.connected, n.rssi);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
