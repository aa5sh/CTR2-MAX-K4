// CTR2-Max-5 pin map. Source: docs/hardware-recon.md
// (probe runs plus the LCDWiki ES3C28P pinout).
#pragma once

// Display board: LCDWiki 2.8" ES3C28P (ESP32-S3 N16R8)
#define PIN_LCD_SCLK      12
#define PIN_LCD_MOSI      11
#define PIN_LCD_MISO      13
#define PIN_LCD_CS        10
#define PIN_LCD_DC        46
#define PIN_LCD_RST       -1   // tied to EN
#define PIN_LCD_BL        45   // high = on
#define LCD_H_RES         240
#define LCD_V_RES         320

#define PIN_I2C_SDA       16
#define PIN_I2C_SCL       15
#define PIN_TOUCH_INT     17
#define PIN_TOUCH_RST     18

#define PIN_I2S_MCLK      4
#define PIN_I2S_BCLK      5
#define PIN_I2S_LRCK      7
#define PIN_I2S_DOUT      8
#define PIN_I2S_DIN       6
#define PIN_AMP_EN        1    // low = amplifier enabled
#define PIN_BAT_ADC       9

// CTR2-Max main board
#define I2C_ADDR_EXP_A    0x39 // knob A, knob B, paddle
#define I2C_ADDR_EXP_B    0x3A // knob C, knob D, key/PTT
#define I2C_ADDR_ES8311   0x18
#define I2C_ADDR_TOUCH    0x38

// Expander 0x39 bits (active low)
#define EXPA_DIT          0    // left paddle
#define EXPA_DAH          1    // right paddle
#define EXPA_KNOB_A_1     2
#define EXPA_KNOB_A_2     3
#define EXPA_KNOB_A_SW    4
#define EXPA_KNOB_B_1     5
#define EXPA_KNOB_B_2     6
#define EXPA_KNOB_B_SW    7
// Expander 0x3A bits (active low)
#define EXPB_KEY          0    // KEY/PTT jack tip
#define EXPB_PTT          1    // KEY/PTT jack ring, also pushbutton 2
#define EXPB_KNOB_C_1     2
#define EXPB_KNOB_C_2     3
#define EXPB_KNOB_C_SW    4
#define EXPB_KNOB_D_1     5
#define EXPB_KNOB_D_2     6
#define EXPB_KNOB_D_SW    7

// Direct GPIO (active low, externally pulled up)
#define PIN_KNOB_E_A      2
#define PIN_KNOB_E_B      3
#define PIN_KNOB_E_SW     14
#define PIN_BTN1          44   // UART0 RX pin, used as a button
#define PIN_BTN3          43   // UART0 TX pin, used as a button
#define PIN_BTN4          21
