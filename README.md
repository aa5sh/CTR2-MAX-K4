# CTR2-K4

Firmware that turns a **Lynovation CTR2-Max-5** controller into a WiFi front panel for an
**Elecraft K4**. It needs no computer and no USB cable to the radio. The CTR2 joins your WiFi, talks
to the K4 directly, shows the radio's live state on its 2.8" screen, and keys CW from its own
paddle jack.

![CTR2-Max running CTR2-K4 in front of an Elecraft K4](docs/images/ctr2-max-with-k4.jpg)

> This project is independent. It is not affiliated with or endorsed by Lynovation, Elecraft or
> the AetherSDR project. Flashing it replaces the CTR2-Max's stock firmware; see
> [Going back to stock](#going-back-to-stock).

## Features

- **Direct K4 link over WiFi.** Plain CAT on TCP port 9200 by default, with a 7-15 ms round trip on
  a LAN. The K4 remote-server protocol on port 9205 (with password) is also supported. Changes made
  on the radio or by other software show up immediately.
- **Live display.** VFO A and B, mode, band, split/sub/RIT/XIT flags, and Main and Sub S-meters.
  On transmit the meters switch to PO, SWR, ALC and compression. Mode and band changes pop up, and
  tapping the mode or band opens a picker.
- **Every control is assignable.** Each knob has turn, push+turn, press and hold actions; each
  button has press and hold. Assign them on the device. The screen shows each knob's assignment and
  value, and a legend for the four buttons.
- **CW.** An on-device iambic A/B keyer with dit/dah memory, plus a straight key, and a shaped
  sine-wave sidetone through the built-in speaker. Speed, pitch, iambic mode, paddle reverse and
  weight all follow the K4's own settings. Keying goes to the K4 through its remote-key stream
  (`KZ`), so the radio times each element and WiFi jitter can't change element lengths. It has
  been tested on the air and spotted by the Reverse Beacon Network.
- **PTT** on pushbutton 2 or the KEY/PTT jack's ring.
- **Setup is done entirely on the touchscreen.** WiFi (scan, saved networks with passwords, one-tap
  switching), K4 address and port, CW and PTT, control assignments and display settings. The USB
  console is only needed for debugging.
- **WiFi that copes with mesh networks.** It joins the strongest node, skips nodes that refuse it,
  and falls back to other saved networks. Your preferred network (the last one you picked) wins
  whenever it's in range.
- **Battery gauge.** If the optional internal LiPo is fitted, the status bar shows its estimated
  charge, warns when it runs low, and hides the gauge when the battery switch is off.

## Screens

<img src="docs/images/ctr2-max-closeup.jpg" width="420" alt="Close-up of the CTR2-Max showing the main screen">

| Receive | Transmit | Band menu | Settings |
|---|---|---|---|
| ![Main screen on receive](docs/images/screen-main-rx.png) | ![Main screen on transmit](docs/images/screen-main-tx.png) | ![Band menu](docs/images/screen-band-menu.png) | ![Settings menu](docs/images/screen-settings.png) |

| WiFi | K4 Radio | CW & PTT | Knobs & buttons |
|---|---|---|---|
| ![WiFi settings](docs/images/screen-settings-wifi.png) | ![K4 connection settings](docs/images/screen-settings-k4.png) | ![CW and PTT settings](docs/images/screen-settings-cw.png) | ![Control assignments](docs/images/screen-settings-controls.png) |

The photos show the real device. The screen images were rendered on a computer from the firmware's
own UI code, with sample radio data and made-up network details.

## Hardware

The CTR2-Max-5 is a Lynovation main board (five encoders, four pushbuttons, and paddle and
KEY/PTT jacks) wired to an LCDWiki **ES3C28P** 2.8" display board:
- ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM)
- ILI9341 240x320 display with FT6336 capacitive touch
- ES8311 codec driving a speaker amplifier for sidetone
- LiPo charger, with the battery voltage on GPIO9 through a 2:1 divider

Knobs A-D, the paddle and the key/PTT inputs go through two PCF8574A I/O expanders on I2C. Knob E
(the VFO) and buttons 1, 3 and 4 are wired directly to GPIOs. The full pin map and how it was
worked out are in [docs/hardware-recon.md](docs/hardware-recon.md).

## Building and flashing

Requirements: **ESP-IDF v6.0.3** with the `esp32s3` target.

```bash
cd firmware/ctr2k4
. ~/esp/esp-idf-v6.0.3/export.sh
idf.py build
idf.py -p /dev/cu.usbmodem3101 flash
```

The serial port name varies; on macOS it is usually `/dev/cu.usbmodem*`. If the CTR2 is running
other firmware that doesn't expose a serial port, hold **BOOT** (rear panel) while plugging in USB
to enter download mode.

**Back up first.** Before the first flash, save the whole 16 MB flash so you can get the stock
firmware back:

```bash
esptool -p /dev/cu.usbmodem3101 read-flash 0 0x1000000 ctr2max_full_backup.bin
```

Keep that file private. A flash image can contain saved WiFi passwords and your Lynovation
registration. CTR2-K4 also stores its WiFi and K4 passwords unencrypted in flash, so erase the
device before you sell it or give it away (`esptool erase-flash`).

## First-time setup (on the device)

1. Tap the **status bar** at the top of the screen to open **Settings**. Long-pressing button 4
   or knob D also opens it.
2. **WiFi:** wait for the scan, tap your network and type the password. The password is shown
   while you type, and the keyboard uses large keys. The network is saved, and from then on it
   connects with a single tap. Use **Use** in the saved list to switch between, for example, home
   WiFi and your phone's hotspot.
3. **K4 Radio:** enter the K4's IP address and choose **9200 CAT (recommended)**. Use **Test** to
   check it answers, then **Save**.
4. **CW & PTT:** keying and PTT are on by default. Set the sidetone volume here.

### On the K4
- The K4 must be on the same network as the CTR2.
- **Port 9200 (plain CAT):** this is what CTR2-K4 uses by default. On the K4 it was tested on, it
  answered without any changes.
- **Port 9205 (remote server):** needs the K4's remote server enabled with a password (globe →
  SERVER SETTINGS). It streams audio and panadapter data to every client; on a weak WiFi link that
  measured at 400-670 ms round trip, which is why 9200 is the default. See
  [docs/k4-protocol.md](docs/k4-protocol.md).
- Neither port is encrypted. Keep the link on your LAN, and use a VPN to operate from elsewhere.

## Default controls

| Knob | Turn | Push + turn | Press | Hold |
|---|---|---|---|---|
| **A** | AF gain | Sub AF | Mute | Sub RX on/off |
| **B** | RF gain | NR level | NR | NB |
| **C** | Power | Keyer WPM | Mode menu | CW keying on/off |
| **D** | Filter width | IF shift | ANF | Settings |
| **E** (VFO) | VFO A | VFO A x100 | Tuning step 1/10/100/1k Hz | RIT clear |

| Button | Press | Hold |
|---|---|---|
| **1** | Band + | Band menu |
| **2** | PTT (while "PTT on button 2" is on; otherwise Mode +) | Mode - |
| **3** | Split | RIT on/off |
| **4** | Sub RX | Settings |

Change any of these in **Settings → Knobs & buttons**. Changes are saved immediately.

## WiFi notes

- The ESP32-S3 has a **2.4 GHz radio only**.
- **Saved networks:** up to 8, each with its password. The one you picked most recently is
  *preferred* and is used whenever it's in range. Otherwise the CTR2 joins the strongest saved
  network it can see. For example, it uses home WiFi at home and your phone's hotspot on the road.
  On an iPhone, turn on **Maximize Compatibility** so the hotspot uses 2.4 GHz, and keep the
  **Personal Hotspot** screen open while the CTR2 joins. iPhones only accept new devices while that
  screen is open; once joined, the CTR2 stays connected.
- **Settings → WiFi → Saved networks:** each saved network has **Use** (make it preferred and switch
  to it) and a trash button (forget it). The preferred network is shown in green. Tapping a network
  in the scan list also makes it preferred; saved networks don't ask for the password again.
- **Fallbacks:** the preferred network is tried even when a scan misses it, up to 3 times, before
  the CTR2 settles for another saved network. A node that refuses once is retried without locking
  to its channel.
- **Mesh networks:** the CTR2 picks the strongest node itself. A node that refuses it twice in a
  row is skipped for 3 minutes. If every node refuses, it keeps retrying every 10 seconds.
- **UniFi:** with 2.4 GHz on channel 1, every UniFi node refused the ESP32-S3 (auth expired, reason
  2). On channel 11 a U7 Lite accepted it at -50 dBm. If the CTR2 won't join your UniFi network,
  try a different 2.4 GHz channel first.
- **Settings → WiFi** shows the node and channel it's connected to, and has **Rejoin strongest
  node**.
- Signal weaker than about -75 dBm makes tuning and CW lag. The WiFi page warns about it.

## Battery

The CTR2-Max takes an optional 1S 3.7 V LiPo (up to 2000 mAh) behind the battery switch on the side.
The display board charges it from USB at about 300 mA up to 4.2 V.

- **Status bar:** a battery icon and percentage sit left of the WiFi indicator. They're grey
  normally, amber below 20% and red below 3.55 V, when a one-time "Battery low" popup appears.
- **Accuracy:** there's no fuel-gauge chip, so the percentage is estimated from voltage with a
  standard LiPo discharge curve. While USB is charging the battery the reading is pushed up a
  little; unplug USB for the truest number. The hardware can't report "charging" or "full".
- **Switch off:** with the switch off, the charger still holds the sense pin near 4.1 V, so voltage
  can't tell whether a battery is connected. With no cell, though, the charger cycles and the
  reading swings by about 70 mV; a connected cell keeps it flat. The firmware measures that swing
  (`ripple` in the `bat` command) and hides the gauge when it's above 16 mV. Measured: 0-13 mV
  with the battery connected, 21-36 mV with the switch off.

## USB console (for debugging)

```bash
screen /dev/cu.usbmodem3101 115200
```

Exit screen with Ctrl-A, then K, then Y. Commands:

| Command | What it does |
|---|---|
| `status` | WiFi node and signal, saved networks, K4, display settings, battery, memory |
| `bat` | Battery voltage, estimated charge, raw ADC reading and ripple |
| `bat scan` | Raw battery-pin samples at several rates (diagnostics) |
| `k4stat` | K4 link state, ping time, and the radio state as the CTR2 sees it |
| `trace 1` / `trace 0` | Print CAT traffic to and from the K4 (S-meter and keepalive hidden) |
| `cat FA;` | Send any CAT command to the K4 |
| `wifiscan` | List networks in range |
| `wifi "ssid" "password"` | Save a network and make it preferred |
| `k4 <ip> [port] ["password"]` | Set the K4 address |
| `k4port 9200` | Switch between port 9200 and 9205 |
| `cw` | Show CW settings; `cw tx 0/1`, `cw vol`, `cw tone`, `cw mode a/b`, `cw rev`, `cw kzl` |
| `ptt 0/1`, `bl <0-100>`, `flip 0/1`, `reboot` | PTT, backlight, screen flip, restart |

## Going back to stock

- **Full restore** (stock firmware plus AetherCTR2, with your Lynovation registration):

  ```bash
  esptool -p /dev/cu.usbmodem3101 write-flash 0 ctr2max_full_backup.bin
  ```

- **Stock only:** flash Lynovation's merged firmware image at offset `0x0` using their
  instructions. That brings back the stock firmware but not AetherCTR2.

Lynovation's firmware and manuals are not part of this repository.

## Repository layout

| Path | Contents |
|---|---|
| `firmware/ctr2k4/` | The firmware (ESP-IDF, LVGL 9) |
| `firmware/probe/` | Pin-mapping probe firmware used to work out the hardware |
| `docs/hardware-recon.md` | Chip, eFuses, partition table and the full pin map |
| `docs/k4-protocol.md` | How the K4 link works, with latency measurements |

Main firmware modules in `firmware/ctr2k4/main/`:

| File | Role |
|---|---|
| `k4link.c` | Connection, login, keepalive and command queue |
| `radio.c` | Radio state model, built from the K4's responses |
| `controls.c` | Assignable function map |
| `keyer.c` | Iambic keyer, straight key, KZ keying and PTT |
| `sidetone.c` | ES8311 sidetone |
| `inputs.c` | Expander polling, encoder decoding and press/hold detection |
| `ui.c` | Main screen, meters and popups |
| `settings_ui.c` | Settings screens |
| `net.c` | WiFi: saved networks and node selection |
| `battery.c` | Battery voltage, charge estimate and switch-off detection |

## References and credits

- [Elecraft K4 Programmer's Reference](https://ftp.elecraft.com/K4/Manuals%20Downloads/)
- [K4remote](https://github.com/dc0sk/K4remote) and VFO-Knob's
  [K4 notes](https://github.com/Guru-RF/VFO-Knob) documented the remote protocol on port 9205
- [QK4](https://github.com/mikeg-dal/QK4)'s K4 command list
- [LCDWiki ES3C28P](https://www.lcdwiki.com/2.8inch_ESP32-S3_Display) for the display board pinout
- The CTR2-Max hardware is by Lynn Hansen KU7Q ([Lynovation](https://ctr2.lynovation.com/))

**Regulatory note:** Lynovation removed WiFi from its stock CTR2-Max firmware because it could not
confirm FCC certification for the display board. Enabling WiFi with this firmware is the operator's
choice and responsibility.

## License

Copyright (C) 2026 Michael Morgan (AA5SH)

CTR2-K4 is free software under the [GNU General Public License v3.0](LICENSE). It comes with no
warranty. Libraries downloaded during the build (ESP-IDF, LVGL and Espressif components) keep their
own licenses.
