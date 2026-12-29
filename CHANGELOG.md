# Changelog

> Русская версия: [CHANGELOG.ru.md](CHANGELOG.ru.md)

## 2.4.0 — 2026-12-29

### Firmware

- **Second independent UAC2 playback function (`uac2s`) for stereo up to
  705.6/768 kHz.** It has its own IAD, AudioControl interface, Input Terminal
  (`bNrChannels=2`, `bmChannelConfig=0x3`), AudioStreaming interface and
  endpoint, configured as 2-channel/32-bit PCM 44.1–768 kHz. Linux
  `snd-usb-audio` sees one USB card with two playback PCM devices:
  `hw:N,0` (8ch, "USB Audio") and `hw:N,1` (2ch stereo, "USB Audio #1").
  Windows keeps the clean 8-channel 7.1 endpoint on the first UAC2 function.
- Registered after the vendor raw function so existing interface numbers and
  MS OS 2.0/1.0 descriptor targets stay unchanged; first UAC2 function keeps
  8ch PCM 7.1 up to 384 kHz and stereo DSD Alt 2. Vendor/ASIO and DSD paths
  unchanged.
- Windows endpoint revision: `bcdDevice=0x0325`, serial `PC0325`.
- Verified on hardware (Linux host): one card with `hw:1,0` 8ch and `hw:1,1`
  stereo; `aplay -D hw:1,1` at 768 kHz runs in the board as `uac_card3`
  `rate=768000 channels=2` with I2S MCLK 49.152 MHz and `uac2_router` owning
  the capture; `aplay -D hw:1,0` at 384 kHz 8ch still works; repeated
  play/stop runs complete without errors. Windows enumeration verified: two
  playback devices are visible — Stereo and 7.1 (separate UAC2 functions).
- **Linux host installer:** `purecore-linux-setup.sh install` now also
  installs an `alsa-card-profile` profile set and udev rule so PipeWire shows
  two outputs in the normal mixer (`PureCore 7.1`, `PureCore Stereo 768`, and
  combined `PureCore 7.1 + Stereo 768`), plus a PipeWire drop-in allowing
  705.6/768 kHz clock rates. The 8-channel endpoint itself does not switch to
  stereo; select the stereo output for 705.6/768 kHz.
- **Windows ASIO driver:** PCM `preferredSize` is capped at 2048 frames; above
  384 kHz the driver accepts all 8 host channels opened by Roon even with a
  2.0 layout but streams L/R only (channels 2–7 ignored), so stereo 705.6/768
  kHz initializes and plays; init parameters are logged to `PureCoreAsio.log`.
- Verified on hardware: Roon ASIO 768 kHz opens and streams (`uac_card2`
  `rate=768000 channels=2`, `uac2_router` owns capture, I2S `RUNNING`,
  `MCLK=49.152 MHz`, no dmesg errors).

## 2.3.1 — 2026-12-29

### Firmware

- **Removed the UAC2 stereo PCM alternate setting (Alt 3).** Keeping a
  2-channel alt alongside the 8-channel PCM alt in the same AS interface
  prevented Windows `usbaudio2.sys` from building any speaker configuration,
  so the 7.1 speaker setup disappeared. Function A again exposes only PCM
  Alt 1 (8 channels, 7.1 mask `0x63F`, up to 384 kHz) and DSD Alt 2 (stereo).
- Stereo content now uses the 8-channel UAC2 endpoint up to 384 kHz;
  705.6/768 kHz stereo remains available over ASIO/WinUSB.
- **Windows endpoint revision:** `bcdDevice=0x0324`, serial `PC0324`.
- Verified on hardware: Windows 7.1 speaker configuration is available again;
  8-channel UAC2/ASIO playback and 44.1↔384 switching work.

## 2.3.0 — 2026-12-28

### Firmware

- **UAC2 stereo PCM alternate setting (Alt 3):** in addition to the 8-channel
  7.1 PCM Alt 1 and DSD Alt 2, Function A now exposes a 2-channel 32-bit PCM
  alternate setting (44.1–768 kHz). Stereo WASAPI clients such as Roon and
  Qobuz select it; 7.1/multichannel content still uses Alt 1.
- **High-bandwidth isochronous OUT fix:** UAC2 capture requests are now sized
  from `usb_endpoint_maxp() × usb_endpoint_maxp_mult()` (3072 bytes for the
  HS endpoint) instead of the base 1024 bytes. This fixes 8-channel 352.8/384
  kHz, where 1536-byte packets were truncated and playback stalled with
  repeated underruns. Verified: continuous 8ch/384 kHz UAC2 playback runs at
  ~384k frames/s with stable playback delay and no XRUNs.
- **I2S stop deadlock fix:** removed `cancel_delayed_work_sync()` and
  `mutex_lock()` from the ALSA `TRIGGER STOP` callback, which deadlocked with
  44.1↔384 switching. The stop path still asserts mute and clears the DMA
  ring via `rockchip_i2s_tdm_apply_mute(true)` so DACs without a mute input
  go silent. Verified on hardware: 44.1↔384 switching in both directions and
  local 8ch/384 `snd_pcm_drop` pass without hanging.
- **Windows endpoint revision:** `bcdDevice=0x0323`, serial `PC0323` (MS OS
  2.0 `T2_NrJacks=1`, `T2_J1_ChannelMapping=0x63F`).
- Verified on hardware: Roon WASAPI stereo 44.1 and 384 kHz; 8-channel PCM
  384 kHz through UAC2; continuous 384 kHz stability run.
- **Release packaging fix:** full UBIFS/SquashFS builds now clean the BusyBox build directory after an Extremely Minimal build. Previously they inherited the minimal BusyBox config and lost `ifconfig`/`ip`/`ping`/`wget`, so eth0 never came up (SSH/network unavailable) in the 2.3.1 and first 2.4.0 builds.

### Windows ASIO

- No protocol changes; `PureCoreASIO.dll` and `PureCoreASIO-Setup-2.3.0.exe`
  are rebuilt with the 2.3.0 version resource.

## 2.2.0 — 2026-12-28

### Firmware

- **8-channel PCM (UAC2/WASAPI and ASIO/WinUSB):** Function A UAC2 PCM alt1
  advertises 8 channels with the standard 7.1 speaker mask `0x63F` (1599),
  Microsoft OS 2.0 jack/channel-mapping descriptors (`T2_NrJacks`,
  `T2_J1_ChannelMapping`), and `bcdDevice=0x0322`/serial `PC0322` for a fresh
  Windows endpoint; alt2 DSD remains stereo. Function B accepts 2/4/6/8
  channels through the vendor request `SET_CHANNELS` (0x14). Multichannel PCM
  is limited to 384 kHz (4 parallel I2S data lanes, BCLK=64fs=24.576 MHz at
  384 kHz); stereo keeps 44.1–768 kHz. `uac2_router` opens the selected
  channel count and scales the I2S playback reserve by frame size. Verified
  on hardware: Windows WASAPI/Roon 2.0→7.1 streams 8ch 44.1 kHz through UAC2
  card1 to I2S card0 (`RUNNING`, S32_LE), and a sequential Windows 7.1
  channel test arrives in order on the I2S path as channels 0–7
  (FL, FR, FC, LFE, BL, BR, SL, SR). DSD64–512 remains stereo on both paths.

### Windows ASIO

- `PureCoreASIO.dll` exposes 8 output channels, selects 2/4/6/8 channels
  from `createBuffers`, and returns an explicit error for >2-channel PCM above
  384 kHz. Mock/Wine tests cover stereo, 6/8-channel PCM and 8-buffer DSD
  (stereo payload).

## 2.1.0 — 2026-12-16

### Firmware

- Unified DTB containing both the internal PLL clock tree and external
  45.1584 / 49.152 MHz oscillator trees. A hardware jumper on GPIO4_C0
  (pin 31, 1.8 V) selects the mode at boot: open = PLL, short to GND =
  external MCLK. GPIO1_D1 remains the 44.1/48 frequency-domain selector.
- `rockchip_i2s_tdm` reads the jumper at probe, switches the I2S TX/RX clock
  parents for external mode, and exposes the active source via sysfs
  `mclk_source` (`pll` / `external`).
- `S94ioi2s` derives the clock-routing register from the driver status
  instead of requiring `i2s.conf` or a DTB swap.
- Documentation notes that the default internal PLL mode provides excellent
  sound quality (widely noted by experts); external MCLK is optional.
- Simplified the top-level README for end users; detailed build, flashing and
  repository-layout instructions moved to `docs/BUILD.md`.
- Added Russian-language documentation copies (`*.ru.md`) alongside the
  English originals.
- Added `docs/EXTERNAL-MCLK.md` with the LuckFox Pico MAX pin table
  (jumper GPIO4_C0/pin 31, spare GPIO4_C1/pin 32, MCLK GPIO2_A2/pin 26,
  MCLK_SEL GPIO1_D1/pin 20), jumper wiring, clock requirements and
  verification commands.
- Added the **Extremely Minimal** networkless SquashFS variant: trimmed kernel (no Ethernet/IP stack, no logging, no
  LED/RTC/PWM/MMC/UBIFS/USB-host/NPU/DMA-BUF extras), 4.9 MiB SquashFS rootfs
  without SSH/network packages/logs, minimal BusyBox; staged and validated on
  hardware for PCM/DSD playback. See `docs/EXTREMELY-MINIMAL-SQUASHFS.md`.
- `uac2_router`: vendor Raw/ASIO now has priority over UAC2/WASAPI. While an
  ASIO stream is active, brief Windows system sounds (WASAPI) no longer switch
  the I2S path; UAC2 is selected only when no Raw stream is active or after Raw
  stops.
- **UAC2/WASAPI stability at all PCM rates (2026-12-18):** expanded
  I2S playback reserve to about 300 ms (115712 frames at 384 kHz, 122880 at
  DSD512) with full prefill, and added a closed feedback loop on the actual
  playback ring fill: `u_audio` exposes `fb_target` (sysfs), and `uac2_router`
  adjusts the capture-fill setpoint every 100 ms from `snd_pcm_delay()`.
  This eliminates negative PI windup that slowly drained the playback ring at
  high rates. Verified at 44.1/48/88.2/96/176.4/192/352.8/384 kHz (zero XRUN)
  and DSD64/512.
- Fixed mmap playback start after prefill (explicit `snd_pcm_start()`), and
  added optional diagnostic telemetry enabled only by
  `PURECORE_ROUTER_DIAG=1`; normal firmware writes no `/tmp` log.
- Windows ASIO driver rebuilt against Steinberg ASIO SDK 2.3.5 (updated ABI
  types and 2026 license text; wire ABI and behavior unchanged).

## 2.0.0 — 2026-12-16

### Firmware

- Composite USB gadget with two functions: Function A UAC2 Audio and
  Function B vendor raw (bulk OUT/IN) on USB ID `1209:2468`.
- Vendor function `f_vendor.c` with MS OS 1.0 WinUSB descriptors scoped to
  interface `MI_02`.
- `GET_STATUS` version 2 telemetry (`frames_consumed`, `queued_frames`,
  capture state bits) exported by `u_audio` for closed-loop host pacing.
- 48k-family native DSD rates in UAC2 alt setting 2
  (`linux_rv1106_dsd48_alt2.patch`).
- `uac2_router`: automatic UAC2/vendor source arbitration to I2S/DSD, batched
  ALSA RW transport at high LRCK; no `/tmp` log file is written.
- Init scripts updated (`S98uac2`, `S99uac2_router`); English build/config
  comments documented in `docs/`.

### Windows

- `PureCoreASIO.dll` user-mode ASIO COM server (x64/x86) over in-box WinUSB;
  PCM S32_LE 44.1–768 kHz and native DSD64–512 (44.1 and 48 families).
- Closed-loop ASIO flow control via `GET_STATUS` v2 queue telemetry.
- Inno Setup installer `PureCoreASIO-Setup-2.0.0.exe`; no kernel driver and no
  test signing required.

### Linux host

- Native DSD through stock `snd-usb-audio` using `quirk_alias` or the kernel
  quirk patch (`linux/patch/`).
- Universal setup installer that detects active boot loaders (GRUB,
  grubby, kernelstub, systemd-boot, Raspberry Pi cmdline), prints warnings and
  requires explicit confirmation before modifying the kernel command line.
- Built-in `check` mode in the self-contained `purecore-linux-setup.sh` script.

### Documentation

- Project documentation translated to English for an international audience.
- Added `docs/ARCHITECTURE.md`, `docs/PLAN.md`, `docs/PROTOCOL.md`, and
  `linux/README.md`.
