# 📻 FM Radio for CardputerZero

> 🎧 Native framebuffer FM stereo receiver for **M5Stack CardputerZero** with a **TEA5767HN** module on I2C1 — flicker-free 320×170 "hi-fi receiver" UI, signal-following noise reduction (SNC + HCC + soft mute), hardware auto-search, band scan, presets and a full SOUND menu, packaged as an APPLaunch `.deb`.

![icon](share/images/fmradio.png)

![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)
![Arch](https://img.shields.io/badge/arch-arm64-blue.svg)
![Panel](https://img.shields.io/badge/panel-320%C3%97170-teal.svg)
![Version](https://img.shields.io/badge/version-2.1.0-red.svg)
[![build](https://github.com/sipjjeo/cardputerzero-fm-radio/actions/workflows/build.yml/badge.svg)](https://github.com/sipjjeo/cardputerzero-fm-radio/actions/workflows/build.yml)

## 🖼️ Screenshots (rendered by the app itself)

| Main panel | Band scan |
|---|---|
| ![main](store/screenshots/01-main.png) | ![scan](store/screenshots/02-scan.png) |
| Direct frequency entry | SOUND & RECEPTION menu |
| ![entry](store/screenshots/03-entry.png) | ![sound](store/screenshots/04-sound.png) |

## ✨ Features

- 🔇 **Signal-following noise reduction (`AUTO`, default)** — the TEA5767's own analogue features do the work, the host does not hard-switch anything:
  - **SNC** (stereo noise cancellation): as the signal gets weaker the chip smoothly blends the stereo signal towards mono, so weak stations no longer get wide/noisy stereo separation instead of an abrupt mono cut.
  - **HCC** (high-cut control): automatically attenuates high frequencies when reception gets bad, damping hiss — a built-in adaptive de-noise.
  - **Soft mute (SMUTE)**: mutes very weak / mistuned audio with a gentle fade, so there are no "click" pops.
- 🎚️ **Reception profiles** — `HIFI` (local strong stations: stereo, no high cut, no soft mute), `AUTO` (signal-following SNC + HCC + SMUTE), `DX` (mono + SNC + HCC + SMUTE for distant stations), `CUSTOM` (anything you toggle by hand).
- 🎛️ **SOUND menu (`o`)** — RECEPTION, FORCED MONO, SOFT MUTE, HIGH CUT HCC, STEREO NR SNC, DE-EMPHASIS 50/75 µs, IMAGE SIDE (LOW / HIGH / AUTO), STANDBY, SEEK LEVEL. Saved to `fmradio.cfg`.
- 🎯 **TEA5767 deep tuning (v2.1.0)** — after every retune the driver selects the LO injection side that keeps the ±450 kHz image slot quietest (AN10133 auto-HILO when IMAGE SIDE = AUTO), then centres the carrier with the chip's 7-bit IF counter (fresh write + 27 ms wait + read, nominal 225 kHz ≈ 55 counts, fine PLL steps of 8.192 kHz) — digital AFC against detuning hiss; the hardware seek starts one 98.304 kHz grid step away per AN10133 and the STEREO/MONO badges are debounced so they no longer chatter on weak signals.
- 🔌 **Grove power lifecycle** — the TEA5767 / Grove port is powered only while the app is running: it is switched on (5 V then I2C mux) on entry and both `grove_5v_out` / `grove_fun` are cleared on exit (including SIGINT/SIGTERM), so an always-plugged module is off when you are back in APPLaunch.
- 📺 **Live scan display** — during a band scan or hardware seek the screen is repainted (capped at 40 fps) inside the blocking settle loop, so the frequency read-out and progress move with the tuner instead of freezing.
- ⚡ **Hardware seek** — uses the TEA5767's own SM search mode (chip sweeps, stops at a station at the selected SSL level) instead of stepping 0.1 MHz from the host; up to ~10× faster than the old software sweep, with automatic wrap-around.
- 📡 **Full-band scan** — 87.5–108.0 MHz, finds stations and rebuilds the list.
- 📶 **Live status** — stereo indicator, 16-segment S-meter, LEV, IF counter, SNR status flags (HCC / SNC / SM / de-emphasis) shown live in the header.
- 🖼️ **Flicker-free rendering** — frames are composed in a shadow buffer and only the changed pixel spans are copied to `/dev/fbN`; static regions are never rewritten. Drawing is pure memory work; no I2C traffic in the draw path.
- ⏱️ **Fast retune response** — after every retune the status is polled every 35 ms (vs 500 ms before) for up to 900 ms, then relaxed to 180 ms; the display follows the key press immediately instead of lagging behind.
- 🖥️ **Zero-native** — direct fbdev RGB565 + evdev keyboard, no LVGL/SDL runtime.

> ⚠️ **What "Sony-like Hi-Fi / DSP bass" realistically means here.** The TEA5767 is a pure analogue receiver; there is **no volume register, no RDS, no digital audio output**. Its FM audio leaves the module's own headphone/speaker pads and never enters the Zero's ES8389 ADC, so the Zero software **cannot** apply EQ, DSP bass boost or dynamic range processing to the sound — those would require hardware wiring of the module audio into the Zero's audio ADC plus a software DSP (out of scope of this build). What this build *does* deliver is the real chip-side noise reduction (SNC/HCC/SMUTE), selectable reception profiles (HIFI/AUTO/DX), de-emphasis, injection-side choice and sensitivity selection — i.e. the analogue equivalent of a good radio's reception-quality settings, not a fake EQ.

## 🔌 Wiring (Grove HY2.0-4P)

| Grove wire | CardputerZero | TEA5767 module |
|---|---|---|
| Black (GND) | GND | GND |
| Red (5V) | 5V (Grove EN) | VCC |
| Yellow | **G2 / I2C1 SDA** | SDA |
| White | **G3 / I2C1 SCL** | SCL |

- I2C address: **0x60** (7-bit).
- Default bus: `/dev/i2c-1` (override in `share/fmradio/fmradio.conf` or `FM_I2C`).
- **Grove port mode**: the HY2.0-4P port boots in UART mode with its 5V rail off. On start the app switches it to I2C1 (`/sys/class/leds/grove_fun/brightness` = 1, G4 high) and enables 5V (`/sys/class/leds/grove_5v_out/brightness` = 1), waits for the rail to settle (30 ms per sysfs write) and retries the chip ACK probe (10 × 20 ms). Same toggles exist in APPLaunch `Settings > ExtPort`.

## ⌨️ Keys

| Key | Action |
|---|---|
| `/` `,` | Next / previous station in the list |
| `[` `]` | Hardware seek down / up |
| `d` | Save current frequency |
| `x` | Delete current preset |
| `c` | Toggle SAVED ⇄ SCANNED mode |
| `m` | Mute on / off |
| `f` | Force mono / allow stereo (sets profile to CUSTOM) |
| `s` | Rescan band (or reload presets) |
| `.` `;` | Fine tune −0.10 / +0.10 MHz |
| `0`–`9` | Enter a frequency directly |
| `o` | Open / close SOUND & RECEPTION menu |
| `Enter` | Retune current frequency / in menu: change value |
| `Del` | Cancel scan / seek; in menu: close |
| `Esc` | Short: close menu/entry · Long (~700 ms): exit to APPLaunch |
| `←` `→` | List prev / next · in menu: change value |
| `↑` `↓` | Seek + / − · in menu: select item |

## 🧱 Build

```bash
sudo apt install -y build-essential dpkg-dev gcc-aarch64-linux-gnu
make dist CROSS=aarch64-linux-gnu- ARCH=arm64
# → dist/fmradio_2.1.0-m5stack1_arm64.deb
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
sudo apt install ./fmradio_2.1.0-m5stack1_arm64.deb
# or: sudo dpkg -i fmradio_2.1.0-m5stack1_arm64.deb && sudo apt -f install
```

The launcher restarts via `postinst`; the entry appears in APPLaunch.

## 📝 Changelog

- **v2.1.0** — reception reliability and UX fixes:
  - stereo/mono badge debounced (3 consistent reads to show STEREO, 4 to drop); raw chip flag still used internally;
  - band scan / seek repaint the screen while blocking (frequency now moves during scan; DEL still cancels);
  - TEA5767: fresh IF-counter measurement per AN10133 (write → ≥27 ms → read) and IF-counter centring (digital AFC, clamped to ±3 PLL counts ≈ ±25 kHz);
  - TEA5767: automatic high/low LO injection side selection (image-frequency probe at ±450 kHz, AN10133 §4.5) via new IMAGE SIDE = LOW/HIGH/AUTO menu item (default AUTO);
  - hardware search now starts one 98.304 kHz grid step from the current PLL as required by AN10133 §4.5.2;
  - Grove port powered on when entering the app and switched off on exit (both `grove_5v_out` and `grove_fun`, also for `--shot` and SIGINT/SIGTERM paths).
- **v2.0.0** — UI and reception overhaul:
  - flicker-free double-buffered rendering with span-diff blitting to fbdev;
  - fast status polling after retune (35 ms), no I2C reads in the draw path;
  - new layout: big frequency, 16-segment S-meter, station markers on the band scale, live HCC/SNC/SM/de-emph flags, IF/LEV and list counter;
  - SOUND & RECEPTION menu (`o`) with all TEA5767 bits persisted to `fmradio.cfg`;
  - `AUTO` profile: chip-side signal-following SNC + HCC + soft mute; `HIFI`/`DX`/`CUSTOM` profiles;
  - hardware auto-search via the chip's SM mode for `[` / `]` seek;
  - store screenshots are now real 320×170 renders of the app;
  - Grove power sequencing hardened: if the port is already on (5 V + I2C1) it is left untouched (no extra delay); from off/half-on the app now powers both rails down, waits for discharge, brings 5 V up then the mux, and probes the TEA5767 for ~1.2 s.
- **v1.0.2** — Grove cold-boot fix: the TEA5767 answers on I2C1 only a few ms after the 5V rail / port mux are switched on, so the app now waits 30 ms after each GPIO write and retries the ACK probe (10 × 20 ms). Verified on CardputerZero: cold Grove state → module found automatically, 97.50 MHz with 33 % signal, full-band scan found 22 stations.
- **v1.0.1** — The app switches the Grove port to I2C1 (`grove_fun=1`) and enables its 5V output (`grove_5v_out=1`) on start — no manual `Settings > ExtPort` toggle needed.
- **v1.0.0** — First release: native fbdev 320×170 UI, full-band scan, seek, saved presets, mute & forced mono, arm64 `.deb` for APPLaunch.

## 🗂️ Source & license

- Ported from the Cardputer (ESP32-S3) [cardputer-fm-radio-v2](https://github.com/sipjjeo/cardputer-fm-radio-v2) firmware.
- MIT licensed; the bundled 8×16 ASCII font is derived from GNU Unifont (GPL-2.0-or-later + font embedding exception).
