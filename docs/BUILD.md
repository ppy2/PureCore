# Building and flashing PureCore

> Русская версия: [BUILD.ru.md](BUILD.ru.md)

## Repository layout

```
buildroot/               Buildroot sources for Luckfox/RV1106
ext_tree/                BR2_EXTERNAL: board/luckfox, configs, package, patches
  board/luckfox/         rootfs overlay, init scripts (S98uac2, S99uac2_router)
  configs/               luckfox_pico_max_defconfig, ..._squashfs_defconfig
  package/               uac2_router, buffer_daemon
  patches/               linux_rv1106*.patch (UAC2, f_vendor, composite OS, DSD raw, feedback, feedback target/closed loop, 48k alt2, MCLK, multichannel, isoc request length, I2S stop fix, second UAC2 stereo function)
drivers/                 f_vendor.c (source for the kernel patch)
build_ubifs.sh           build SPI NAND image (UBIFS)
build_squashfs.sh        build the squashfs variant
docs/                    architecture, build, external MCLK, protocol, plan, images
win/                     Windows side: user-mode ASIO driver, tests, tools, installer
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

Luckfox Pico Pro/Max comes preloaded with a factory test image. Flash the
PureCore firmware to the onboard SPI NAND.

### Prerequisites

1. **Windows USB drivers:** [RK DriverAssistant](https://files.luckfox.com/wiki/Omni3576/TOOLS/DriverAssitant_v5.13.zip)
2. **Programming tool:**
   - Windows: [SocToolKit](https://files.luckfox.com/wiki/Luckfox-Pico/Software/SocToolKit_v1.98_20240705_01_win.zip)
   - Linux: [upgrade_tool](https://wiki.luckfox.com/assets/files/upgrade_tool_v2.17-bfd48dcdba9fd8013872ca2abff19a8d.zip)

### Windows flashing to SPI NAND

1. **Install USB drivers**

   <img width="400" alt="Driver Installation" src="images/rk-driver-assistant.png">

2. **Open SocToolKit as Administrator**

   <img width="400" alt="SocToolKit Interface" src="images/soctoolkit-rv1106.png">

3. **Connect the device in Mask ROM mode**
   Hold the BOOT button while connecting to the PC.

4. **Select firmware and flash**
   Browse to `buildroot/output/images/boot.img` and click Download.

   <img width="400" alt="Flashing Process" src="images/soctoolkit-download.png">

### Linux flashing to SPI NAND

1. **Check device connection**

   ```bash
   lsusb
   ```

   <img width="400" alt="Linux USB Detection" src="images/linux-lsusb.png">

2. **Flash firmware**

   ```bash
   sudo upgrade_tool uf buildroot/output/images/boot.img
   ```

   <img width="400" alt="Linux Flashing" src="images/linux-upgrade.png">

### Notes

- The PureCore build generates `boot.img` in `buildroot/output/images/`.
- It contains the kernel, device tree and rootfs for NAND flash boot.
- Ensure the device is in Mask ROM mode (BOOT button held) when flashing.

## Windows driver and installer

The user-mode ASIO driver (`PureCoreASIO.dll`, x64 and x86) and the Inno Setup
installer are built with one script from the repository root:

```bash
./build_win.sh
```

The script runs `make -C win/asio all` and `win/install/build_installer.sh`,
producing `win/build/PureCoreASIO.dll`, `win/build/PureCoreASIO32.dll`,
`win/build/PureCoreCPL.exe` and `win/dist/PureCoreASIO-Setup-2.4.0.exe`.

Dependencies on Debian/Ubuntu:

```bash
sudo apt install make mingw-w64 wine
```

- MinGW-w64 provides `x86_64-w64-mingw32-g++-posix` and
  `i686-w64-mingw32-g++-posix`;
- Wine is used to run the Inno Setup 6 compiler; install Inno Setup 6 into the
  Wine prefix and either use the default `$HOME/.wine-purecore` or set
  `WINEPREFIX`/`ISCC` explicitly, e.g.
  `WINEPREFIX=$HOME/.wine-purecore ISCC=$HOME/.wine-purecore/drive_c/InnoSetup6/ISCC.exe ./build_win.sh`;
- the ASIO SDK headers are already vendored in `win/asio/sdk/`, so no SDK
  download is needed;
- on Windows, the DLLs can be built with MinGW-w64/MSYS2 and the installer
  natively with Inno Setup 6 (`iscc win\install\PureCoreASIO.iss`) after
  placing the DLLs in `win/build/`; `build_win.sh` is for Linux/WSL.

## First start and system access

After flashing, the device is accessible via SSH for development and debugging:

- **IP address:** `10.10.10.10`
- **Login:** `root`
- **Password:** `purefox`

```bash
ssh root@10.10.10.10
# Password: purefox
```

Available services:

- **SSH** — remote shell and file transfer
- **uac2_router** — USB audio → I2S router with automatic UAC2/vendor source
  selection and feedback control
- **buffer_daemon** — legacy UAC2 buffer monitoring helper
- **S98uac2 / S99uac2_router** — gadget setup and router startup scripts

See also: [`ARCHITECTURE.md`](ARCHITECTURE.md),
[`EXTERNAL-MCLK.md`](EXTERNAL-MCLK.md), [`PROTOCOL.md`](PROTOCOL.md),
[`PLAN.md`](PLAN.md), [`../linux/README.md`](../linux/README.md),
[`../win/README.md`](../win/README.md).
