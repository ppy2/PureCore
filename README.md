# PureCore 2.4.0 — USB Hi-Resolution Audio Interface

> Русская версия: [README.ru.md](README.ru.md)

**Version:** 2.4.0

PureCore turns a small, inexpensive Luckfox Pico Pro/Max (RV1106G2/G3) Linux
board into a high-resolution **USB → I2S/DSD** audio bridge. It plays PCM up to
768 kHz and native DSD64–512 with bit-accurate output — without an FPGA/DSP
board, without proprietary USB-bridge firmware, and without any proprietary
driver on Linux.

The result is a compact, clean, driver-friendly Hi-End bridge made from
commonly available parts: a small Linux board, the standard kernel,
open-source Buildroot scripts and standard USB audio classes.

## Features

- **USB Audio Class 2 (UAC2)** — Windows WASAPI with no custom driver
  (`usbaudio2.sys`); Linux ALSA with stock `snd-usb-audio`.
- **Native DSD64–512** — on both Windows and Linux, without DoP.
- **Windows ASIO** — our user-mode ASIO driver `PureCoreASIO.dll` over
  in-box WinUSB; no kernel-mode driver, no signing, no `testsigning`.
- **PCM 44.1–768 kHz** in both 44.1 and 48 kHz families; **DSD64–512** in both
  families.
- **Stereo and 8-channel PCM (7.1)** — UAC2 exposes two independent audio
  functions: a single 8-channel PCM device with the standard 7.1 mask `0x63F`
  (Microsoft OS 2.0 jack/channel-mapping descriptors, up to 384 kHz; used by
  Windows/WASAPI) and a dedicated stereo PCM device (2 channels, up to
  705.6/768 kHz; used by Linux `snd-usb-audio`). The separate stereo function
  keeps Windows' 7.1 speaker configuration intact. ASIO/WinUSB supports
  2/4/6/8 output channels, with stereo up to 768 kHz and multichannel up to
  384 kHz; DSD stays stereo. Verified on hardware: 8-channel 44.1/384 through
  UAC2, stereo 768 through the second UAC2 function, and a sequential 7.1
  test arrives in order (FL, FR, FC, LFE, BL, BR, SL, SR).
- **Composite auto-routing** — UAC2/WASAPI and vendor/ASIO share one I2S/DSD
  output; vendor/ASIO has priority, so brief Windows system sounds routed via
  WASAPI do not interrupt an active ASIO stream.
- **Closed-loop pacing** — device queue telemetry and playback-ring feedback keep PC and I2S in sync at every PCM rate.
- **ASIO tray monitor** — while ASIO streams, a tray icon opens a read-only
  control panel with PCM/DSD format, buffer, queue fill and error counters.
- **Optional external MCLK** — the internal PLL already sounds excellent;
  external 45.1584/49.152 MHz clocking is an optional upgrade selected by one
  jumper.
- **Verified stability** — long DSD512 sessions, zero XRUNs.
- **Open source** — MIT for PureCore code (third-party components keep
  their own licenses; see [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md)).

**Good to know:** native DSD on Windows requires PureCore ASIO; WASAPI is
PCM-only. WASAPI and ASIO cannot stream to I2S simultaneously. UAC2/WASAPI
offers stereo (up to 768 kHz) and 8-channel 7.1 PCM (up to 384 kHz); ASIO
supports 2/4/6/8 channels up to 384 kHz. DSD remains stereo. No multichannel DAC
is required for the bridge itself — it outputs 8-channel PCM over four I2S
DATA lanes (two channels per lane) up to 384 kHz.

## How it works

```
Windows / Linux host → USB composite gadget (UAC2 + vendor raw)
                     → uac2_router → I2S / DSD DAC (e.g. DSC2)
```

Architecture and design details: [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

## Quick start

**Hardware:** LuckFox Pico Pro (RV1106G2, 128 MB DDR3L) or Pico Max (RV1106G3,
256 MB DDR3L) — the boards share the same pinout and use the same firmware
image. Both variants are supported and DSD512 playback has been confirmed on
both; see
[`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for RAM figures and validation
status. USB connection, I2S/DSD DAC.

**Build the firmware:**

```bash
./build_ubifs.sh
# or
./build_squashfs.sh
```

**Flash:** use `buildroot/output/images/boot.img` with SocToolKit (Windows) or
`upgrade_tool` (Linux). Full build, flashing and first-start instructions are in
[`docs/BUILD.md`](docs/BUILD.md).

**Windows driver and installer:** `./build_win.sh` builds `PureCoreASIO.dll`
(x64/x86) and `PureCoreASIO-Setup-2.4.0.exe` (see [`win/README.md`](win/README.md)).

After flashing the default access is:

```bash
ssh root@10.10.10.10   # password: purefox
```

## External clock option

The default internal-PLL mode already provides excellent sound quality — many
experts and listeners rate it very highly — so external clocking is
**optional**. If used, put a jumper on LuckFox Pico MAX **pin 31 (GPIO4_C0,
1.8 V)**: open = internal PLL, short to pin 33 (GND) = external MCLK. Full pin
table, wiring and verification: [`docs/EXTERNAL-MCLK.md`](docs/EXTERNAL-MCLK.md).
External mode is implemented and documented; hardware validation is still
pending.

## Documentation

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — architecture, USB
  functions, routing and constraints.
- [`docs/BUILD.md`](docs/BUILD.md) — repository layout, building, flashing
  and first start.
- [`docs/EXTERNAL-MCLK.md`](docs/EXTERNAL-MCLK.md) — external MCLK, LuckFox
  Pico Pro/Max pin table and jumper.
- [`docs/EXTREMELY-MINIMAL-SQUASHFS.md`](docs/EXTREMELY-MINIMAL-SQUASHFS.md) — **Extremely Minimal** networkless SquashFS variant (hardware-validated PCM/DSD).
- [`docs/PROTOCOL.md`](docs/PROTOCOL.md) — Function B vendor protocol.
- [`docs/PLAN.md`](docs/PLAN.md) — implementation plan and history.
- [`win/README.md`](win/README.md) — Windows ASIO DAC driver, tests and
  installer.
- [`linux/README.md`](linux/README.md) — native DSD on Linux via `snd-usb-audio`.
- [`CHANGELOG.md`](CHANGELOG.md) — version history.

Russian documentation copies: [`README.ru.md`](README.ru.md) and `*.ru.md`
next to each English document.

## Credits and license

Special thanks to Vladimir Aleev (https://github.com/aleev/ale-linux-rv1106)
for the initial idea and I2S implementation on RV1106.

PureCore original code is MIT — see [`LICENSE`](LICENSE).
The Windows ASIO driver (`win/asio`, excluding the vendored SDK) is GPL-3.0-or-later;
the Linux kernel patches are GPL-2.0; Buildroot and firmware components keep their own
licenses; the Steinberg ASIO SDK is used under its GPLv3 option. See
[`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md) and [`LICENSES/`](LICENSES/).
