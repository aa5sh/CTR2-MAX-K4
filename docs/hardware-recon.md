# CTR2-Max hardware recon (2026-11-30)

Everything here was read only. Nothing on the device was written.

## Chip
- ESP32-S3 (QFN56), revision v0.2, 240 MHz dual core, WiFi and BT LE
- 8 MB embedded PSRAM (AP_3v3), 16 MB quad flash (manufacturer 0x5e, device 0x4018)
- USB mode: USB-Serial/JTAG. It enters download mode at `/dev/cu.usbmodem3101`.

## Security
- Secure boot: **disabled** (`SECURE_BOOT_EN = False`, no secure-boot key purposes)
- Flash encryption: **disabled** (`SPI_BOOT_CRYPT_CNT = 0`)
- `DIS_DOWNLOAD_MODE`, `DIS_PAD_JTAG` and `WR_DIS` are all 0
- Result: unsigned custom firmware will boot.

## Partition table (0x8000)
| name      | type | subtype  | offset   | size    |
|-----------|------|----------|----------|---------|
| nvs       | data | nvs      | 0x009000 | 20 KB   |
| otadata   | data | ota      | 0x00e000 | 8 KB    |
| app0      | app  | ota_0    | 0x010000 | 3 MB    |
| spiffs    | data | spiffs   | 0x310000 | 896 KB  |
| coredump  | data | coredump | 0x3f0000 | 64 KB   |
| actr2_nvs | data | nvs      | 0x400000 | 64 KB   |
| app1      | app  | ota_1    | 0x410000 | 3 MB    |
| app2      | app  | ota_2    | 0x710000 | 3 MB    |

- app0: Lynovation stock firmware v2.00.02, Arduino-ESP32 (ESP-IDF v4.4.7)
- app1 and app2: AetherCTR2 0.9.8, ESP-IDF v6.0.3, built Nov 10 2026

## Peripherals (from strings in the firmware images)
- Display: **ILI9341** over SPI, 320x240, driven by LVGL 9 through `esp_lvgl_port`
- Audio codec: **ES8311** over I2C and I2S (sidetone and speaker). The stock firmware also references an **ES7210** mic ADC.
- Encoders: AetherCTR2 links the **PCNT** pulse-counter driver, which points to encoders wired directly to GPIOs
- The firmware also uses LEDC (backlight PWM), I2C master and TinyUSB.
- Not yet known: the GPIO pin map, the touch controller, and the button and CW/PTT jack pins

## Backup
- `backup/ctr2max_full_backup.bin` is a full 16 MB image (gitignored, not committed)
- SHA-256: `56d04c7f33c0dc821ec6e5de30844ffaec93eeeeeae704d180cf554cfc64c237`
- To restore:

  ```
  esptool -p /dev/cu.usbmodem3101 write-flash 0 backup/ctr2max_full_backup.bin
  ```

## From Lynovation's CTR2-Max-5 Hardware Manual v1.02 (not included in this repository)
- The display is a generic 2.8" capacitive-touch board with an integrated ESP32-S3. It is a separate board from the CTR2-Max main board.
- The main board connects to the display board by cable: three 4-conductor JST 1.25 mm cables and one 2-conductor JST 1.25 mm cable. A 6-conductor JST 2.0 mm cable goes to the Paddle and Key/PTT jack board.
  - So a reduced set of display-board GPIOs, possibly I2C plus a few direct lines, carries all five encoders, the nine switches and the key inputs. The IC on the main board may be an I/O expander. Confirm this with a probe firmware.
- Knobs A to D are detented encoders. Knob E is a smooth VFO encoder. All five have push switches.
- There are four pushbuttons. Pushbutton #2 is hardwired to the external PTT input (RING of the Key/PTT jack).
- Paddle: 3.5 mm stereo jack. Key/PTT: 3.5 mm stereo jack (tip is the key, ring is PTT, shared with pushbutton #2). Both are **inputs only**.
- The sidetone drives a 1.2 W amplifier into the internal speaker. An optional Sidetone Audio Interface board adds a transformer-isolated line out.
- The BOOT and RESET buttons are on the rear panel, next to the USB-C port.
- Battery: optional 1S LiPo, up to 2000 mAh. The display board draws 35 mA at all times.

## Stock firmware package (not included in this repository)
- `CTR2-Max_v20002/CTR2-Max_v20002.bin` (972,848 bytes) is a merged image for offset 0x0 (bootloader, partition table and app0).
- Writing it at 0x0 restores stock firmware v2.00.02 but leaves app1 and app2 untouched. The full backup above is the complete restore.

## Pin map (probe firmware runs, 2026-11-30)

The display board is the LCDWiki **2.8" ESP32-S3 Display ES3C28P** (N16R8). Its pins are from
https://www.lcdwiki.com/2.8inch_ESP32-S3_Display. The probe confirmed the I2C pins, touch INT and
the Expand-connector pins.

### Display board (ES3C28P)
| Function | GPIO | Notes |
|---|---|---|
| LCD SPI SCK / MOSI / MISO | 12 / 11 / 13 | ILI9341V, 240x320 |
| LCD CS / DC | 10 / 46 | |
| LCD RST | EN | shared with chip reset |
| Backlight | 45 | high = on (probe read it as EXT-LOW at rest) |
| I2C SDA / SCL | **16 / 15** | confirmed by scan. Shared by touch, ES8311 and the CTR2 expanders |
| Touch FT6336G | addr 0x38, INT 17, RST 18 | INT confirmed (bursts on touch) |
| ES8311 codec | addr 0x18 | |
| I2S MCLK / BCLK / LRCK / DOUT / DIN | 4 / 5 / 7 / 8 / 6 | |
| Speaker amp (FM8002E) enable | 1 | **low = enabled** |
| Battery ADC | 9 | 2:1 divider (pin reads ~2.03 V at 4.06 V). With the battery switch off the charger still holds it near 4.1 V but with a ~70 mV, ~50 ms sawtooth; a connected cell keeps it flat |
| RGB LED (WS2812) | 42 | |
| SD card | 38 CLK, 40 CMD, 39/41/48/47 D0-D3 | not used by CTR2 |
| BOOT | 0 | |

### CTR2-Max main board inputs
Two PCF8574A-style I2C expanders sit at **0x39** and **0x3A**. Their inputs are active low and read `FF` at
rest. No interrupt line was seen, so they must be polled (about every 5 ms works).

| Control | Where | Bits / pins |
|---|---|---|
| Knob A turn / push | 0x39 | bits 2,3 / bit 4 |
| Knob B turn / push | 0x39 | bits 5,6 / bit 7 |
| Knob C turn / push | 0x3A | bits 2,3 / bit 4 |
| Knob D turn / push | 0x3A | bits 5,6 / bit 7 |
| Knob E (VFO, smooth) turn / push | GPIO | **2, 3** / **14** (direct, so the PCNT hardware can be used) |
| Paddle (PDLS jack) | 0x39 | **bit 0 = left paddle (dit by default), bit 1 = right paddle (dah)**. Add a paddle-reverse setting. The right contact chatters slightly, so debounce about 3 ms. Plugging in the paddle briefly toggles bit 1. |
| Straight key (KEY/PTT tip) | 0x3A | bit 0 |
| Ext PTT (KEY/PTT ring) = Pushbutton 2 | 0x3A | bit 1 |
| Pushbutton 1 | GPIO | 44 (UART0 RX pin, repurposed) |
| Pushbutton 3 | GPIO | 43 (UART0 TX pin, repurposed) |
| Pushbutton 4 | GPIO | 21 |

Implications:
- The console must use USB-Serial/JTAG, because GPIO43/44 are buttons.
- Paddle keying through I2C polling adds up to one poll period of latency, about 2-5 ms. That's fine for a keyer.
- 0x50 also ACKs on the bus (possibly an EEPROM on the main board). Raw reads failed, so it's unused for now.
