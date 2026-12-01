// CTR2-Max hardware probe.
// Only reads pins: every candidate GPIO is an input. Nothing is driven,
// except the open-drain I2C scan, which runs only when you type 's'.
//
// Over the USB console:
//   - classifies each pin at boot (externally HIGH / LOW / floating)
//   - then streams pin edges, so turning a knob or pressing a button shows its GPIOs
// Commands: 'c' re-classify, 's' I2C scan on externally-high pin pairs,
//           'r' reset edge counters, 'h' help.

#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "rom/ets_sys.h"
#include "soc/gpio_reg.h"
#include "soc/soc.h"

// Excluded: 19/20 (USB D-/D+) and 26-37 (flash plus octal PSRAM on the ESP32-S3R8).
static const int CAND[] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,21,
                           38,39,40,41,42,43,44,45,46,47,48};
#define NCAND (sizeof(CAND)/sizeof(CAND[0]))

enum { CLS_FLOAT, CLS_HIGH, CLS_LOW, CLS_ODD };
static const char *CLS_NAME[] = {"float", "EXT-HIGH", "EXT-LOW", "odd"};
static int cls[49];

static volatile uint32_t edges[49];
static volatile int level[49];
static volatile bool paused;

static inline uint64_t read_all(void) {
    return (uint64_t)REG_READ(GPIO_IN_REG) | ((uint64_t)REG_READ(GPIO_IN1_REG) << 32);
}

static void set_input(int pin, bool pu, bool pd) {
    gpio_config_t c = {
        .pin_bit_mask = 1ULL << pin, .mode = GPIO_MODE_INPUT,
        .pull_up_en = pu, .pull_down_en = pd, .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&c);
}

static void classify(void) {
    printf("\n=== Pin classification (pull-up read / pull-down read) ===\n");
    for (int i = 0; i < NCAND; i++) {
        int p = CAND[i];
        set_input(p, true, false);  ets_delay_us(2000); int up = gpio_get_level(p);
        set_input(p, false, true);  ets_delay_us(2000); int dn = gpio_get_level(p);
        cls[p] = (up && dn) ? CLS_HIGH : (!up && !dn) ? CLS_LOW : (up && !dn) ? CLS_FLOAT : CLS_ODD;
        printf("GPIO%02d  pu=%d pd=%d  %s\n", p, up, dn, CLS_NAME[cls[p]]);
        set_input(p, true, false);  // keep pull-ups on while monitoring
    }
    printf("=== done. EXT-HIGH pins have external pull-ups or are driven: I2C, UART TX, expander INT, buttons with pull-ups.\n\n");
}

static void i2c_scan(void) {
    paused = true;
    vTaskDelay(pdMS_TO_TICKS(20));
    esp_log_level_set("i2c.master", ESP_LOG_NONE);
    esp_log_level_set("i2c.common", ESP_LOG_NONE);
    int hi[NCAND], nh = 0;
    for (int i = 0; i < NCAND; i++) if (cls[CAND[i]] == CLS_HIGH && CAND[i] != 0) hi[nh++] = CAND[i];
    printf("\n=== I2C scan over %d EXT-HIGH pins (%d pairs) ===\n", nh, nh * (nh - 1));
    for (int a = 0; a < nh; a++) for (int b = 0; b < nh; b++) {
        if (a == b) continue;
        i2c_master_bus_config_t bc = {
            .i2c_port = I2C_NUM_0, .sda_io_num = hi[a], .scl_io_num = hi[b],
            .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        i2c_master_bus_handle_t bus;
        if (i2c_new_master_bus(&bc, &bus) != ESP_OK) continue;
        char found[256] = ""; int nf = 0, timeouts = 0;
        for (int addr = 0x08; addr <= 0x77 && timeouts < 3; addr++) {
            esp_err_t r = i2c_master_probe(bus, addr, 10);
            if (r == ESP_OK) { nf++; snprintf(found + strlen(found), sizeof(found) - strlen(found), " 0x%02X", addr); }
            else if (r == ESP_ERR_TIMEOUT) timeouts++;
        }
        i2c_del_master_bus(bus);
        if (nf && nf < 40) printf("SDA=GPIO%02d SCL=GPIO%02d ->%s\n", hi[a], hi[b], found);
    }
    for (int i = 0; i < NCAND; i++) set_input(CAND[i], true, false);
    printf("=== scan done. Known: ES8311=0x18, FT6x36=0x38, CST816=0x15, GT911=0x5D/0x14, CST328=0x1A,\n"
           "    TCA9555/PCA9555/MCP23017=0x20-0x27, PCF8574/A=0x20-0x27/0x38-0x3F, AW9523=0x58-0x5B\n\n");
    for (int i = 0; i < 49; i++) edges[i] = 0;
    paused = false;
}

// Core 1: tight poll loop that counts edges on every candidate pin.
static void poll_task(void *arg) {
    uint64_t mask = 0;
    for (int i = 0; i < NCAND; i++) mask |= 1ULL << CAND[i];
    uint64_t prev = read_all() & mask;
    for (;;) {
        if (paused) { vTaskDelay(1); prev = read_all() & mask; continue; }
        uint64_t now = read_all() & mask, diff = now ^ prev;
        while (diff) {
            int p = __builtin_ctzll(diff); diff &= diff - 1;
            edges[p]++; level[p] = (now >> p) & 1;
        }
        prev = now;
        ets_delay_us(50);
        static int n; if (++n >= 200) { n = 0; vTaskDelay(1); }  // yield about every 10 ms
    }
}

// Core 0: print pins that changed in each 100 ms window.
static void report_task(void *arg) {
    uint32_t last[49] = {0};
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (paused) continue;
        char line[512]; int len = 0;
        for (int i = 0; i < NCAND; i++) {
            int p = CAND[i]; uint32_t e = edges[p];
            if (e < last[p]) last[p] = 0;  // counters were reset
            if (e != last[p]) {
                len += snprintf(line + len, sizeof(line) - len, "  GPIO%02d +%" PRIu32 " (now %d)", p, e - last[p], level[p]);
                last[p] = e;
            }
        }
        if (len) printf("[%7.2f]%s\n", esp_timer_get_time() / 1e6, line);
    }
}


// 'x': watch the bus on SDA=16/SCL=15. Raw 2-byte reads only, with no writes.
// Prints every change at the addresses that answered the scan.
static volatile bool xwatch;
static void xwatch_task(void *arg) {
    static const uint8_t addrs[] = {0x39, 0x3A, 0x50};
    i2c_master_bus_config_t bc = {
        .i2c_port = I2C_NUM_1, .sda_io_num = 16, .scl_io_num = 15,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    if (i2c_new_master_bus(&bc, &bus) != ESP_OK) { printf("bus init failed\n"); vTaskDelete(NULL); }
    i2c_master_dev_handle_t dev[3];
    uint8_t last[3][2]; bool have[3] = {0};
    for (int i = 0; i < 3; i++) {
        i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addrs[i], .scl_speed_hz = 100000 };
        i2c_master_bus_add_device(bus, &dc, &dev[i]);
    }
    printf("=== I2C watch on 0x39 0x3A 0x50 (raw reads) ===\n");
    for (;;) {
        if (!xwatch) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
        for (int i = 0; i < 3; i++) {
            uint8_t b[2] = {0};
            esp_err_t r = i2c_master_receive(dev[i], b, 2, 20);
            if (r != ESP_OK) continue;
            if (!have[i] || b[0] != last[i][0] || b[1] != last[i][1]) {
                printf("[%7.2f] I2C 0x%02X: %02X %02X\n", esp_timer_get_time() / 1e6, addrs[i], b[0], b[1]);
                last[i][0] = b[0]; last[i][1] = b[1]; have[i] = true;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

static void help(void) {
    printf("Commands: c=classify  s=I2C scan  x=I2C watch on/off  r=reset counters  h=help\n"
           "Turn ONE control at a time and note which GPIOs move.\n");
}

void app_main(void) {
    usb_serial_jtag_driver_config_t uc = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    usb_serial_jtag_driver_install(&uc);
    usb_serial_jtag_vfs_use_driver();
    setvbuf(stdout, NULL, _IONBF, 0);
    vTaskDelay(pdMS_TO_TICKS(1500));
    printf("\n\n##### CTR2-Max probe #####\n");
    classify();
    help();
    xTaskCreatePinnedToCore(poll_task, "poll", 4096, NULL, 5, NULL, 1);
    xTaskCreatePinnedToCore(report_task, "report", 6144, NULL, 4, NULL, 0);
    xTaskCreatePinnedToCore(xwatch_task, "xwatch", 4096, NULL, 3, NULL, 0);
    for (;;) {
        uint8_t ch;
        if (usb_serial_jtag_read_bytes(&ch, 1, portMAX_DELAY) == 1) {
            switch (ch) {
                case 'c': paused = true; vTaskDelay(20); classify(); paused = false; break;
                case 's': i2c_scan(); break;
                case 'r': for (int i = 0; i < 49; i++) edges[i] = 0; printf("counters reset\n"); break;
                case 'x': xwatch = !xwatch; printf("I2C watch %s\n", xwatch ? "ON" : "OFF"); break;
                case 'h': help(); break;
                default: break;
            }
        }
    }
}
