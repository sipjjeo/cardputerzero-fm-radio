# 📻 FM Radio for CardputerZero

> 🎧 A native framebuffer FM stereo receiver app for the **M5Stack CardputerZero**, driven by a **TEA5767HN** module over **I2C1**. 320×170 dark-theme panel, full-band scan, seek, saved presets, mute and forced mono — packaged as an APPLaunch `.deb`.

![icon](share/images/fmradio.png)

![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)
![Arch](https://img.shields.io/badge/arch-arm64-blue.svg)
![Panel](https://img.shields.io/badge/panel-320%C3%97170-teal.svg)
[![build](https://github.com/sipjjeo/cardputerzero-fm-radio/actions/workflows/build.yml/badge.svg)](https://github.com/sipjjeo/cardputerzero-fm-radio/actions/workflows/build.yml)

## 🖼️ Screenshots

| Main panel | Band scan overlay |
|---|---|
| ![main](store/screenshots/01-main.png) | ![scan](store/screenshots/02-scan.png) |
| Direct frequency entry | Saved presets |
| ![entry](store/screenshots/03-entry.png) | ![preset](store/screenshots/04-preset.png) |

## ✨ Features

- 📡 **Full-band scan** — 87.5–108.0 MHz swept in 0.10 MHz steps; a station is accepted at signal level ≥ 6/15, or ≥ 4/15 with the stereo pilot. Hits within 0.26 MHz are merged, keeping the strongest one.
- ⏭️ **Seek up / down** — jumps to the next / previous listenable station, with a second confirmation read after 25 ms to reject flicker.
- ⭐ **Saved presets** — favourite frequencies persist in `RadioSta.txt` under `~/.config/fmradio/`; switch between `SAVED` and `SCANNED` lists.
- 🎚️ **Chip controls** — mute, forced mono, soft mute, high-cut control (HCC), stereo noise cancellation (SNC), de-emphasis selectable, standby, high-side injection.
- 📶 **Live status** — stereo indicator, 4-bit signal level bar, IF counter, band-limit flag and PLL readback on the panel.
- 🖥️ **Zero-native UI** — direct `/dev/fbN` RGB565 rendering + evdev keyboard, no LVGL / SDL runtime dependency; single small `aarch64` ELF.

## 🔌 Wiring (Grove HY2.0-4P)

| Grove wire | CardputerZero | TEA5767 module |
|---|---|---|
| Black (GND) | GND | GND |
| Red (5V) | 5V (Grove EN) | VCC |
| Yellow | **G2 / I2C1 SDA** | SDA |
| White | **G3 / I2C1 SCL** | SCL |

- I2C address: **0x60** (7-bit).
- Default bus: `/dev/i2c-1` (override in `share/fmradio/fmradio.conf` or `FM_I2C`).
- **Grove port mode**: the HY2.0-4P port boots in UART mode with its 5V rail off. The app switches it to I2C1 (`/sys/class/leds/grove_fun/brightness` = 1, G4 high) and enables 5V (`/sys/class/leds/grove_5v_out/brightness` = 1) on start; the same toggles are in APPLaunch `Settings > ExtPort`.

> 🔊 **Audio note** — the TEA5767 is a pure analog receiver. It has **no volume register, no RDS decoder and no digital audio output**. The FM audio leaves the module's own headphone / speaker pads; the Zero only tunes the chip and displays status. Feeding that audio into the Zero's ES8389 ADC for on-board playback requires a hardware patch (MIC1/MIC2 or TRRS mic pin) and is **not** part of this build.

## ⌨️ Keys

| Key | Action |
|---|---|
| `/` `,` | Next / previous station in the list |
| `[` `]` | Seek down / up |
| `d` | Save current frequency |
| `x` | Delete current preset |
| `c` | Toggle SAVED ⇄ SCANNED mode |
| `m` | Mute on / off |
| `f` | Force mono / allow stereo |
| `s` | Rescan band (or reload presets) |
| `.` `;` | Fine tune −0.10 / +0.10 MHz |
| `0`–`9` | Enter a frequency directly |
| `Enter` | Retune current frequency / dismiss toast |
| `Del` | Cancel scan / seek; backspace in entry |
| `Esc` | Short: close entry · Long (~700 ms): exit to APPLaunch |
| `←` `→` | List prev / next · `↑` `↓` seek + / − |

## 🧱 Build

Cross-compile for the device from an x86_64 Linux host:

```bash
sudo apt install -y build-essential dpkg-dev gcc-aarch64-linux-gnu
make dist CROSS=aarch64-linux-gnu- ARCH=arm64
# → dist/fmradio_1.0.2-m5stack1_arm64.deb
```

Host smoke test (memory panel, no framebuffer / chip required):

```bash
make host
./build/fmradio-host --fb none --shot /tmp/shot.ppm
```

CI builds both `amd64` and `arm64` packages on every push (see `.github/workflows/build.yml`).

## 📦 Package layout

```
usr/share/APPLaunch/
├── applications/fmradio.desktop
├── bin/
│   ├── fmradio            # aarch64 ELF
│   └── run-fmradio        # wrapper (config dir + I2C bus)
├── share/
│   ├── images/fmradio.png
│   └── fmradio/
│       ├── fmradio.conf
│       └── RadioSta.txt
```

## 🚀 Install on device

```bash
sudo apt install ./fmradio_1.0.2-m5stack1_arm64.deb
# or: sudo dpkg -i fmradio_1.0.2-m5stack1_arm64.deb && sudo apt -f install
```

The launcher restarts via `postinst`; the entry appears in APPLaunch.

## 📝 Changelog

- **v1.0.2** — Grove cold-boot fix: the TEA5767 answers on I2C1 only a few ms after the 5V rail / port mux are switched on, so the app now waits 30 ms after each GPIO write and retries the ACK probe (10 × 20 ms). Verified on CardputerZero: cold Grove state → module found automatically, 97.50 MHz with 33 % signal, full-band scan found 22 stations.
- **v1.0.1** — The app switches the Grove port to I2C1 (`grove_fun=1`) and enables its 5V output (`grove_5v_out=1`) on start — no manual `Settings > ExtPort` toggle needed.
- **v1.0.0** — First release: native fbdev 320×170 UI, full-band scan, seek, saved presets, mute & forced mono, arm64 `.deb` for APPLaunch.

## 🗂️ Source & license

- Ported from the Cardputer (ESP32-S3) [cardputer-fm-radio-v2](https://github.com/sipjjeo/cardputer-fm-radio-v2) firmware.
- MIT licensed; the bundled 8×16 ASCII font is derived from GNU Unifont (GPL-2.0-or-later + font embedding exception).
