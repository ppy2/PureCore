# PureCore 2.1 — USB Hi-Resolution Audio Interface

> Русская версия: [README.ru.md](README.ru.md)

**Version:** 2.1.0

Embedded Linux system for Luckfox Pico PRO/MAX (RV1106) that turns the board
into a high-resolution USB audio bridge to I2S/DSD. Version 2.0 introduces a
**composite USB device** with two functions: **driverless Windows WASAPI**
through the stock UAC2 class, a **user-mode Windows ASIO driver**
(`PureCoreASIO.dll`) over in-box WinUSB, and **native DSD on Linux** through
the standard ALSA USB audio driver.

- **USB ID:** `0x1209:0x2468` (pid.codes, "Hi-Resolution Audio Interface",
  owner PureCore, MIT). The old `152A:8852` is not used.
- **Function A — UAC2 Audio:** stock `usbaudio2.sys` on Windows → WASAPI (PCM
  44.1–768 kHz), no custom driver required; stock `snd-usb-audio` on Linux →
  ALSA PCM and native DSD64–512 via UAC2 alt setting 2 (`DSD_U32_BE`).
- **Function B — vendor raw (`f_vendor`):** in-box WinUSB (MS OS 1.0
  descriptors) → **our user-mode ASIO driver** `PureCoreASIO.dll` → ASIO PCM
  S32_LE 44.1–768 kHz + native DSD64–512. Windows ASIO requires this user-mode
  driver, but no kernel-mode driver, driver signing or `testsigning` is needed.

## What's new in 2.1

- Unified DTB with both internal PLL and external 45.1584 / 49.152 MHz clock
  trees; hardware jumper on GPIO4_C0 (LuckFox Pico MAX pin 31) selects the
  mode at boot and the driver reports it via sysfs `mclk_source`.
- Complete external MCLK documentation with the LuckFox Pico MAX pin table:
  [`docs/EXTERNAL-MCLK.md`](docs/EXTERNAL-MCLK.md). The internal PLL mode
  already provides excellent sound quality according to multiple experts;
  external clocking is a facultative option.

## What's new in 2.0

- Composite UAC2 + vendor raw USB gadget with automatic `uac2_router`
  arbitration to the existing I2S/DSD path (last active source wins; fallback
  when the active stream stops).
- Windows: user-mode `PureCoreASIO.dll` over in-box `winusb.sys`; the vendor
  interface (`MI_02`) is bound automatically through MS OS 1.0 descriptors.
  ASIO supports PCM 44.1–768 kHz and native DSD64–512 in both 44.1 and 48
  families.
- Closed-loop ASIO pacing using `GET_STATUS` version 2 queue telemetry
  (`frames_consumed`, `queued_frames`) — no host-only timer drift.
- Linux host: native DSD through `snd-usb-audio` using the `quirk_alias`
  workaround or a kernel quirk patch, plus a consent-gated boot-loader-aware
  installer (`linux/tools/purecore-linux-setup.sh`).
- Gadget-side 48k-family native DSD fix for UAC2 alt2
  (`linux_rv1106_dsd48_alt2.patch`) and `uac2_router` batched RW transport
  for stable long-duration DSD512 playback.
- English documentation for an international audience; full architecture,
  protocol and implementation plan in `docs/`.

## Hardware

- **Target:** Rockchip RV1106 (ARM Cortex-A7), Luckfox Pico PRO/MAX
- **USB mode:** device/gadget (USB → I2S audio bridge)
- **Audio output:** I2S DAC / DSD path (e.g. DSC2)
- **Max sample rate:** PCM 768 kHz/32-bit and DSD512
- **Clock source:** internal RV1106 PLL (default) or external 45.1584 /
  49.152 MHz oscillators selected by a hardware jumper on **GPIO4_C0
  (LuckFox Pico MAX pin 31, 1.8 V)**: open (internal pull-up) = internal PLL,
  short to GND (pin 33) = external MCLK. GPIO4_C1 (pin 32) is a spare 1.8 V
  GPIO; GPIO1_D1 (pin 20) remains the 44.1/48 kHz frequency-domain selector
  and must not be used for the jumper. See [`docs/EXTERNAL-MCLK.md`](docs/EXTERNAL-MCLK.md)
  for the complete pin table, wiring and verification steps.

## Precision clocking

The firmware can generate audio clocks from the RV1106 internal PLL or from
external 45.1584 / 49.152 MHz oscillators, providing timing comparable to
dedicated crystal oscillators. Many experts and listeners report that the
internal PLL mode already delivers unexpectedly good sound quality; external
MCLK is therefore an optional/facultative enhancement, not a requirement for
high-quality playback. A single unified DTB contains both clock trees; the I2S
driver reads the GPIO4_C0 jumper at probe time and reports the active source in
`/sys/devices/platform/ffae0000.i2s/mclk_source` (`pll` or `external`).
`S94ioi2s` uses that status to configure the SoC clock routing.

## Supported modes

| Host | Driver / transport | API | Formats | Status |
|------|---------------------|-----|---------|--------|
| Windows 10/11 | USB Audio 2.0 (in-box `usbaudio2.sys`) | WASAPI | PCM 44.1–768 kHz | Working |
| Windows 10/11 | in-box WinUSB + user-mode `PureCoreASIO.dll` | ASIO | PCM 44.1–768 kHz + native DSD64–512 | Working |
| Linux | `snd-usb-audio` (UAC2 alt2, quirk_alias / quirk patch) | ALSA | PCM + native DSD64–512 | Working |

**Features:**

- Driverless Windows WASAPI PCM through the standard USB Audio 2.0 class
  (`usbaudio2.sys`; no custom driver).
- Windows ASIO PCM and native DSD64–512 through our user-mode
  `PureCoreASIO.dll` ASIO driver over in-box WinUSB, without a kernel-mode
  driver or test signing.
- Linux native DSD via UAC2 alt setting 2 and the `snd-usb-audio` quirk.
- Automatic source routing between UAC2/WASAPI and vendor/ASIO streams to
  I2S/DSD; only one source is active at a time.
- Closed-loop ASIO flow control based on device-side queue telemetry.

**Limitations:**

- On Windows, native DSD requires PureCore ASIO; WASAPI without the ASIO DLL
  is PCM-only.
- UAC2/WASAPI and vendor/ASIO cannot stream to I2S simultaneously.
- 48k-family DSD over UAC2 alt2 requires the `linux_rv1106_dsd48_alt2.patch`
  firmware patch included in this tree (rebuild and flash `boot.img`).
- The vendor function is exclusive to one host application at a time.

## System access

After flashing, the device is accessible via SSH for development and
debugging:

- **IP address:** `10.10.10.10`
- **Login:** `root`
- **Password:** `purefox`

```bash
ssh root@10.10.10.10
# Password: purefox
```

### Available services

- **SSH:** remote shell access and file transfer
- **uac2_router:** USB audio → I2S router with automatic UAC2/vendor source
  selection and feedback control
- **buffer_daemon:** real-time buffer monitoring helper (legacy UAC2 mode)
- **S98uac2 / S99uac2_router:** gadget setup and router startup scripts

<img width="400" height="600" alt="image" src="https://github.com/user-attachments/assets/83a82f51-19bb-4a88-975b-d6e05b4e3b74" />

## Repository layout

```
buildroot/               Buildroot sources for Luckfox/RV1106
ext_tree/                BR2_EXTERNAL: board/luckfox, configs, package, patches
  board/luckfox/         rootfs overlay, init scripts (S98uac2, S99uac2_router)
  configs/               luckfox_pico_max_defconfig, ..._squashfs_defconfig
  package/               uac2_router, buffer_daemon
  patches/               linux_rv1106*.patch (UAC2, f_vendor, composite OS, DSD raw, feedback, 48k alt2)
drivers/                 f_vendor.c (source for the kernel patch)
build_ubifs.sh           build SPI NAND image (UBIFS)
build_squashfs.sh        build the squashfs variant
docs/                    ARCHITECTURE.md, PLAN.md, PROTOCOL.md, images/
win/                     Windows side: user-mode ASIO DLL, tests, tools, installer
linux/                   Linux host: native-DSD quirk, modprobe config, check/setup scripts
```

## Building the firmware

Requirements and commands follow the original PureCore build. The scripts
`build_ubifs.sh` and `build_squashfs.sh` configure Buildroot through
`BR2_EXTERNAL=../ext_tree` and produce images in `buildroot/output/images/`.

```bash
./build_ubifs.sh
# or
./build_squashfs.sh
```

Manual steps:

```bash
cd buildroot
make BR2_EXTERNAL=../ext_tree luckfox_pico_max_defconfig
make
```

Output: `buildroot/output/images/boot.img` (kernel + DTB + rootfs for SPI NAND).

## Flashing the device

Luckfox Pico Pro/Max comes preloaded with a factory test image. Users must
flash the PureCore firmware to onboard flash.

### Prerequisites

1. **Windows USB drivers:** [RK DriverAssistant](https://files.luckfox.com/wiki/Omni3576/TOOLS/DriverAssitant_v5.13.zip)
2. **Programming tool:**
   - Windows: [SocToolKit](https://files.luckfox.com/wiki/Luckfox-Pico/Software/SocToolKit_v1.98_20240705_01_win.zip)
   - Linux: [upgrade_tool](https://wiki.luckfox.com/assets/files/upgrade_tool_v2.17-bfd48dcdba9fd8013872ca2abff19a8d.zip)

### Windows flashing to SPI NAND flash

1. **Install USB drivers**

   <img width="400" alt="Driver Installation" src="docs/images/rk-driver-assistant.png">

2. **Open SocToolKit as Administrator**

   <img width="400" alt="SocToolKit Interface" src="docs/images/soctoolkit-rv1106.png">

3. **Connect the device in Mask ROM mode**
   Hold the BOOT button while connecting to the PC.

4. **Select firmware and flash**
   Browse to `buildroot/output/images/boot.img` and click Download.

   <img width="400" alt="Flashing Process" src="docs/images/soctoolkit-download.png">

### Linux flashing to SPI NAND flash

1. **Check device connection**

   ```bash
   lsusb
   ```

   <img width="400" alt="Linux USB Detection" src="docs/images/linux-lsusb.png">

2. **Flash firmware**

   ```bash
   sudo upgrade_tool uf buildroot/output/images/boot.img
   ```

   <img width="400" alt="Linux Flashing" src="docs/images/linux-upgrade.png">

### Notes

- The PureCore build generates `boot.img` in `buildroot/output/images/`.
- It contains the kernel, device tree and rootfs for NAND flash boot.
- Ensure the device is in Mask ROM mode (BOOT button held) when flashing.

## Project documentation

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — composite USB architecture,
  functions, routing and constraints.
- [`docs/PROTOCOL.md`](docs/PROTOCOL.md) — Function B vendor protocol and
  WinUSB transport.
- [`docs/PLAN.md`](docs/PLAN.md) — implementation plan and stage history.
- [`win/README.md`](win/README.md) — building, testing and installing
  `PureCoreASIO.dll`.
- [`linux/README.md`](linux/README.md) — native DSD on a Linux host via
  `snd-usb-audio` (`quirk_alias` or kernel patch).
- [`CHANGELOG.md`](CHANGELOG.md) — version history.

## Credits

Special thanks to Vladimir Aleev (https://github.com/aleev/ale-linux-rv1106)
for the initial idea and implementation of I2S on RV1106.

## License

MIT (see [`LICENSE`](LICENSE)).
