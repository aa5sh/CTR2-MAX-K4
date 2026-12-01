#include "sidetone.h"
#include "board.h"
#include <math.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"

static const char *TAG = "sidetone";

#define RATE        16000
#define BLOCK       32          // frames per write (2 ms)
#define RAMP_MS     5           // rise and fall time

static esp_codec_dev_handle_t dev;
static volatile bool key_down;
static volatile float freq = 600, amp = 0.5f;

void sidetone_key(bool down) { key_down = down; }

void sidetone_set(int f, int vol) {
    if (f >= 300 && f <= 1200) freq = f;   // f = 0 leaves the pitch unchanged
    if (vol >= 0 && vol <= 100) amp = vol / 100.0f;
}

static void tone_task(void *arg) {
    int16_t buf[BLOCK * 2];
    float phase = 0, env = 0;
    const float env_step = 1.0f / (RATE * RAMP_MS / 1000.0f);
    for (;;) {
        float inc = 2.0f * (float)M_PI * freq / RATE;
        for (int i = 0; i < BLOCK; i++) {
            float target = key_down ? 1.0f : 0.0f;
            if (env < target) { env += env_step; if (env > 1) env = 1; }
            else if (env > target) { env -= env_step; if (env < 0) env = 0; }
            // raised-cosine edge shaping
            float shaped = 0.5f - 0.5f * cosf((float)M_PI * env);
            float s = 0;
            if (shaped > 0) { s = sinf(phase) * shaped * amp * 0.8f; phase += inc; if (phase > 2 * M_PI) phase -= 2 * M_PI; }
            else phase = 0;
            int16_t v = (int16_t)(s * 32767);
            buf[2 * i] = v; buf[2 * i + 1] = v;
        }
        esp_codec_dev_write(dev, buf, sizeof buf);   // blocks on the DMA, which paces the loop
    }
}

bool sidetone_init(i2c_master_bus_handle_t bus) {
    i2s_chan_handle_t tx = NULL;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = 3;
    cc.dma_frame_num = 48;          // about 9 ms of buffering: low sidetone latency
    cc.auto_clear = true;
    if (i2s_new_channel(&cc, &tx, NULL) != ESP_OK) return false;
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = PIN_I2S_MCLK, .bclk = PIN_I2S_BCLK, .ws = PIN_I2S_LRCK,
            .dout = PIN_I2S_DOUT, .din = I2S_GPIO_UNUSED,
        },
    };
    sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    if (i2s_channel_init_std_mode(tx, &sc) != ESP_OK) return false;
    i2s_channel_enable(tx);

    audio_codec_i2c_cfg_t ic = { .port = I2C_NUM_0, .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = bus };
    const audio_codec_ctrl_if_t *ctrl = audio_codec_new_i2c_ctrl(&ic);
    audio_codec_i2s_cfg_t dc = { .port = I2S_NUM_0, .tx_handle = tx };
    const audio_codec_data_if_t *data = audio_codec_new_i2s_data(&dc);
    const audio_codec_gpio_if_t *gpio = audio_codec_new_gpio();
    es8311_codec_cfg_t ec = {
        .ctrl_if = ctrl, .gpio_if = gpio, .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = PIN_AMP_EN, .pa_reverted = true,   // the amp is enabled by driving its pin low
        .use_mclk = true,
    };
    const audio_codec_if_t *codec = es8311_codec_new(&ec);
    if (!ctrl || !data || !codec) { ESP_LOGE(TAG, "codec setup failed"); return false; }
    esp_codec_dev_cfg_t cfg = { .dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = codec, .data_if = data };
    dev = esp_codec_dev_new(&cfg);
    esp_codec_dev_sample_info_t fs = { .sample_rate = RATE, .channel = 2, .bits_per_sample = 16 };
    if (esp_codec_dev_open(dev, &fs) != ESP_CODEC_DEV_OK) { ESP_LOGE(TAG, "codec open failed"); return false; }
    esp_codec_dev_set_out_vol(dev, 75);
    xTaskCreatePinnedToCore(tone_task, "sidetone", 4096, NULL, 12, NULL, 1);
    ESP_LOGI(TAG, "sidetone ready");
    return true;
}
