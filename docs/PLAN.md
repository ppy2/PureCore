# PureCore 2.0 — Composite + WinUSB ASIO implementation plan

> Русская версия: [PLAN.ru.md](PLAN.ru.md)

**Goal:** provide two independent devices on Windows without a custom kernel
driver and without test signing: a standard WASAPI device via `usbaudio2.sys`
and an ASIO device via a user-mode DLL + in-box WinUSB on the RV1106 composite
gadget.

**Architecture:** one RV1106 USB device controller presents a single composite
USB device with two functions:
- Function A: UAC2 Audio (PCM 44.1–768 kHz) → `usbaudio2.sys` → WASAPI;
- Function B: vendor-specific raw interface (baseline: bulk OUT + bulk IN
  status, optionally isoch) → MS OS 2.0 descriptors → WinUSB →
  `PureCoreASIO.dll` → ASIO PCM/DSD.
Both functions feed the existing PureCore I2S/DSD path; only one is active at
a time.

**Technology:** RV1106 Linux 6.1 gadget configfs/FunctionFS, existing
`uac2_router`/DSD path, MinGW-w64 for the user-mode ASIO DLL, WinUSB API,
ASIO SDK 2.3.1.

---

## Current context and constraints

- The RV1106 has one USB device controller (one UDC), so "two USB inputs"
  means one composite device with two functions; Windows sees two function
  devices.
- The old `PureCoreAudio.sys` is not used: its kernel component required a
  Microsoft signature and contained a blocking `StartDevice` (the remote
  machine hang incident). The new repository contains no kernel-mode code.
- Project USB ID: **VID 0x1209 / PID 0x2468** (pid.codes, owner PureCore,
  MIT). Use it in the gadget and documentation; do not use the old 152A/8852.
  For a Linux host (snd-usb-audio DSD raw), add the quirk
  `DEVICE_FLG(0x1209, 0x2468, QUIRK_FLAG_DSD_RAW)` in `sound/usb/quirks.c`
  — or use the host `quirk_alias` documented in `linux/README.md`.
- Windows 10 19041 x64 (target machine) supports WinUSB isoch/async APIs, but
  we choose **bulk** for the baseline as more predictable in user-mode; isoch
  is a separate spike/option.
- WinUSB must bind without our INF: via Microsoft OS 2.0 descriptors
  (DeviceInterfaceGUID / compatible WinUSB). This is a separate verification
  step; if configfs cannot do per-interface OS descriptors, extend the gadget
  descriptors manually.
- Function A preserves the current UAC2 descriptors/rates; change them
  minimally so WASAPI does not break.
- Arbitration is required inside the gadget: WASAPI and ASIO streams must not
  write to I2S/DSD simultaneously; one function is active and the other gets
  `busy` or stays silent.

## Stage 0. Repository skeleton (done)

- The v2.0 work was developed in a separate working copy following PureCore
  (`buildroot/`, `ext_tree/` with BR2_EXTERNAL, `drivers/`, `build_ubifs.sh`,
  `build_squashfs.sh`, `docs/`, `win/`, `linux/`) and integrated into the
  PureCore repository as version 2.0.
- Firmware is built with the standard PureCore scripts (`build_ubifs.sh` /
  `build_squashfs.sh`, `make BR2_EXTERNAL=../ext_tree luckfox_pico_max_defconfig`).
- USB ID in the new ext_tree: `0x1209:0x2468` (pid.codes, PureCore); the Linux
  host quirk and S98uac2 were updated.
- Documents: `README.md`, `docs/PLAN.md`, `docs/ARCHITECTURE.md`,
  `docs/PROTOCOL.md`; Linux host setup in `linux/README.md`.
- Windows side: `win/asio/` (user-mode ASIO DLL), `win/tests/`, `win/tools/`.

**Acceptance:** `git status` is clean and `git log` contains the initial commit;
`make BR2_EXTERNAL=../ext_tree luckfox_pico_max_defconfig` in `buildroot/`
runs without errors.

## Stage 1. RV1106 capability check (read-only + decision)

1. Check the UDC endpoint count (dwc3) and whether a composite device with
   two functions fits: `ls /sys/class/udc`,
   `/sys/kernel/config/usb_gadget/*/ep*`, the `drivers/usb/gadget/udc/` tree.
2. Check for `CONFIG_USB_CONFIGFS_F_FS` / `usb_f_fs` and whether FunctionFS
   can be mounted (`mount -t functionfs ...`) in the current Buildroot kernel.
3. Check how the configfs gadget generates MS OS descriptors (`os_desc`):
   can a WinUSB-compatible ID be scoped only to the Function B interface
   without affecting UAC2?
4. Check how the current `uac2_router`/ALSA/DSD path accepts PCM/DSD from a
   second source (whether a separate ALSA substream or a shared ring is
   needed).

**Acceptance:** a written report `docs/SPIKE-RV1106.md` with command outputs
and the decision: FunctionFS or a dedicated gadget function; bulk or isoch;
MS OS descriptor scheme or fallback.

## Stage 2. Composite gadget: UAC2 + empty vendor function

1. Build/prepare the composite gadget configuration: Function A (existing
   UAC2) + Function B (FunctionFS vendor, bulk OUT + bulk IN, interface 2).
   Add an IAD for the UAC2 function and correct bInterfaceNumber values.
2. Verify on a Linux host: `lsusb -t/-v`, config descriptors, endpoints;
   verify that UAC2 alt settings did not change.
3. Connect to Windows 10: Device Manager should show:
   - UAC2 audio device (WASAPI) — stock `usbaudio2.sys`;
   - a separate vendor function (initially "unknown device" or WinUSB).
   Verify that WASAPI still plays (without our kernel driver).

**Acceptance:** Windows sees two function devices; PureCore WASAPI plays PCM
44.1/48/96/192/384/768 (verify availability); the device does not disconnect.

## Stage 3. Binding Function B to WinUSB without our INF

1. Implement Microsoft OS 2.0 descriptors for the Function B interface
   (DeviceInterfaceGUID / WinUSB). If configfs cannot do it, add descriptor
   generation to the gadget code/script.
2. Verify on Windows: the vendor interface receives `winusb.sys` automatically;
   `pnputil /enum-devices` shows the device without Code 28/39 (no signature
   or test mode required).
3. Verify opening through `CreateFile` by DeviceInterfaceGUID from a simple
   WinUSB API application.

**Acceptance:** Function B is accessible from user-mode via WinUSB without
installing a legacy INF, without `testsigning`, and without signature errors;
the GUID is stable across reconnections.

## Stage 4. Function B protocol and audio-path integration (PCM)

1. Document the protocol (`docs/PROTOCOL.md`): vendor control requests
   SET_FORMAT (rate, PCM/DSD), START/STOP, GET_STATUS; bulk OUT — raw
   interleaved stereo 32-bit frames; bulk IN — status/consumed counters;
   backpressure via NAK when the ring is full.
2. Implement bulk OUT reception in a ring buffer in FunctionFS userspace (or
   the gadget function) and feed the existing ALSA/I2S path; implement
   arbitration: opening Function B stops/silences the UAC2 stream (or returns
   busy), and vice versa.
3. Test on the Linux bench: send WAV/test frames and check I2S with an
   analyzer/BIFF/loopback; verify bit-perfect output (compare streams).
4. Race test: simultaneous WASAPI and ASIO attempts → one stream gets a
   refusal, the other works; switching without rebooting Windows.

**Acceptance:** PCM 44.1–768 kHz passes through Function B to I2S bit-perfect;
sample-rate switching works; Q/underrun counters are correct; no conflicts.

## Stage 5. User-mode ASIO DLL (WinUSB transport)

1. In `win/asio/`, unpack the ASIO SDK headers and create a new
   `PureCoreAsio` project (COM server from the old `win/asio`, but with a
   WinUSB transport).
2. Implement the WinUSB transport: interface open, control requests, bulk
   OUT, status IN read, `bufferSwitch` pacing based on device-consumed frames
   (analogous to `WAIT_PLAYED`, but user-mode with timeouts; asynchronous
   WinUSB transactions, no infinite waits).
3. Build x64/x86 DLLs (MinGW), `regsvr32`, test with the console `asio_test`
   (mock transport + real WinUSB) and in Roon.
4. Verify PCM 44.1–768 kHz bit-perfect, on-the-fly rate changes, stop/start.

**Acceptance:** Roon plays PCM through "PureCore ASIO (WinUSB)" without errors
or drops; `asio_test` passes PCM tests; the log is written to
`%APPDATA%\PureCore\PureCoreAsio.log`.

## Stage 6. Native DSD in Function B and the ASIO DLL

1. Add the DSD format to the protocol: DSD64/128/256/512 (2.8224–22.5792 MHz),
   packed as in the existing path (4 MSB-first bytes per 32-bit channel word,
   L/R 8 bytes per LRCK frame); ASIO `ASIOSTDSDInt8LSB1` with bit reversal on
   the DLL side.
2. Enable the FPGA DSD path (alt/DSD routing) for Function B in the gadget;
   verify level/spectrum on DSC2 and compare with the reference.
3. Verify DSD64–512 in Roon/HQP, PCM↔DSD switching, stop/start.

**Acceptance:** bit-perfect DSD up to DSD512; spectrum/level match the
reference; the PCM path has not regressed.

## Stage 7. Reliability, performance, packaging

1. Stress: long run (several hours) of PCM 768k and DSD512; track
   underrun/overrun/USB error counters; measure RV1106 CPU/IRQ and thermal
   behavior.
2. Verify hot-plug, Windows suspend/resume, rate changes, repeated ASIO
   open/close, no PnP hangs (timeouts everywhere).
3. Build the installer: `regsvr32` for DLLs (x64/x86), check WinUSB binding,
   user README; no kernel drivers and no test signing.
4. Verify on clean Windows 10/11 with no prior PureCoreAudio installation.

**Acceptance:** a 2+ hour acceptance run without errors; installation on a
clean system without test signing; user documentation.

## Risks and open questions

- **WinUSB isoch vs bulk:** if WinUSB does not provide the needed control
  over variable isochronous packet size/feedback, stay on bulk with sufficient
  buffering; latency will be higher than TUSBAudio, but bit-perfect is
  preserved. Verify in Stage 1/5.
- **MS OS 2.0 descriptors in a composite device:** configfs `os_desc` may be
  device-wide; if it cannot target one interface, generate descriptors
  manually/patch the gadget and verify that usbaudio2 does not receive the
  WinUSB-compatible ID.
- **FunctionFS + UAC2 simultaneously:** verify that composite configfs allows
  f_uac2 + f_fs and that endpoints are sufficient (UAC2: iso OUT + fb IN;
  raw: bulk OUT + bulk IN).
- **Arbitration and switch latency:** UAC2 and raw share one I2S/DSD path;
  define behavior clearly for simultaneous opens (busy/stop).
- **DSD512 on bulk:** ~45 Mbit/s; verify stability and buffering on Windows 10
  and absence of drops under load.
- **Function A:** whether to keep DSD alt setting 2 in UAC2 (WASAPI does not
  need it); keep it as-is initially so usbaudio2 behavior does not change.
