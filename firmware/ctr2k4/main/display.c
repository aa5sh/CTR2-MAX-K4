#include "display.h"
#include "board.h"
#include "esp_log.h"
#include "esp_check.h"
#include "driver/spi_master.h"
#include "driver/ledc.h"
#include "driver/gpio.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_ili9341.h"
#include "esp_lcd_touch_ft5x06.h"
#include "esp_lvgl_port.h"

static const char *TAG = "display";

void display_set_backlight(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, (1023 * percent) / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void backlight_init(void) {
    ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&t);
    ledc_channel_config_t c = {
        .gpio_num = PIN_LCD_BL, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0, .duty = 0, .hpoint = 0,
    };
    ledc_channel_config(&c);
}

lv_display_t *display_init(i2c_master_bus_handle_t bus, bool invert, bool bgr, bool flip) {
    backlight_init();

    spi_bus_config_t buscfg = {
        .sclk_io_num = PIN_LCD_SCLK, .mosi_io_num = PIN_LCD_MOSI, .miso_io_num = PIN_LCD_MISO,
        .quadwp_io_num = -1, .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * 40 * sizeof(uint16_t),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_spi_config_t iocfg = ILI9341_PANEL_IO_SPI_CONFIG(PIN_LCD_CS, PIN_LCD_DC, NULL, NULL);
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &iocfg, &io));

    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_dev_config_t pcfg = {
        .reset_gpio_num = PIN_LCD_RST,
        .rgb_ele_order = bgr ? LCD_RGB_ELEMENT_ORDER_BGR : LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_ili9341(io, &pcfg, &panel));
    esp_lcd_panel_reset(panel);
    esp_lcd_panel_init(panel);
    esp_lcd_panel_invert_color(panel, invert);
    // This panel natively shows the image upside-down mirrored, so mirror Y only to correct it.
    esp_lcd_panel_mirror(panel, false, flip);
    esp_lcd_panel_disp_on_off(panel, true);

    lvgl_port_cfg_t lcfg = ESP_LVGL_PORT_INIT_CONFIG();
    lcfg.task_affinity = 0;  // core 0, which leaves core 1 for input polling and the keyer
    ESP_ERROR_CHECK(lvgl_port_init(&lcfg));

    lvgl_port_display_cfg_t dcfg = {
        .io_handle = io, .panel_handle = panel,
        .buffer_size = LCD_H_RES * 40, .double_buffer = true,
        .hres = LCD_H_RES, .vres = LCD_V_RES,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation = { .swap_xy = false, .mirror_x = false, .mirror_y = flip },
        .flags = { .buff_dma = true, .swap_bytes = true },
    };
    lv_display_t *disp = lvgl_port_add_disp(&dcfg);
    lvgl_port_lock(0);   // dark theme for the Settings widgets
    lv_display_set_theme(disp, lv_theme_default_init(disp, lv_palette_main(LV_PALETTE_BLUE),
                                                     lv_palette_main(LV_PALETTE_GREEN), true, &lv_font_montserrat_14));
    lvgl_port_unlock();

    // Touch (FT6336G, which is FT5x06-compatible)
    esp_lcd_panel_io_handle_t tio = NULL;
    esp_lcd_panel_io_i2c_config_t ticfg = ESP_LCD_TOUCH_IO_I2C_FT5x06_CONFIG();
    ticfg.scl_speed_hz = 400000;
    if (esp_lcd_new_panel_io_i2c(bus, &ticfg, &tio) == ESP_OK) {
        esp_lcd_touch_config_t tcfg = {
            .x_max = LCD_H_RES, .y_max = LCD_V_RES,
            .rst_gpio_num = PIN_TOUCH_RST, .int_gpio_num = PIN_TOUCH_INT,
            .levels = { .reset = 0, .interrupt = 0 },
            .flags = { .swap_xy = 0, .mirror_x = 1, .mirror_y = flip },   // this panel's touch X runs opposite the display
        };
        esp_lcd_touch_handle_t tp = NULL;
        if (esp_lcd_touch_new_i2c_ft5x06(tio, &tcfg, &tp) == ESP_OK) {
            lvgl_port_touch_cfg_t tc = { .disp = disp, .handle = tp };
            lvgl_port_add_touch(&tc);
        } else {
            ESP_LOGW(TAG, "touch init failed");
        }
    }

    display_set_backlight(80);
    ESP_LOGI(TAG, "display up (invert=%d bgr=%d flip=%d)", invert, bgr, flip);
    return disp;
}
