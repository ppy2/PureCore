# Extremely Minimal networkless SquashFS variant

> Русская версия: [EXTREMELY-MINIMAL-SQUASHFS.ru.md](EXTREMELY-MINIMAL-SQUASHFS.ru.md)

All firmware variants are built from the single universal branch with dedicated
scripts. The repository contains the **Extremely Minimal** PureCore firmware —
an aggressively trimmed build for dedicated USB → I2S/DSD playback. It was
produced and hardware-validated in consecutive stages, with network and SSH
removed last:

- read-only SquashFS root filesystem (LZ4, 128K blocks), about **4.9 MiB**;
- no Ethernet/WLAN/IP stack and no network services; no SSH, Dropbear,
  OpenSSL, `ifupdown` or BusyBox network applets;
- no kernel or user-space logging to RAM or storage;
- UART login remains on `ttyS0` (115200 8N1) for recovery only;
- fast-boot `boot.img`/`env.img`.

The normal `master` firmware is unchanged; this is a separate variant.

The audio path is unchanged: `uac2_router` still opens ALSA with
`SND_PCM_ACCESS_RW_INTERLEAVED` and uses `snd_pcm_readi()`/`snd_pcm_writei()`
(copy-user); no mmap transport was introduced. Vendor Raw/ASIO has priority
over UAC2/WASAPI, so brief Windows system sounds do not interrupt an active
ASIO stream.

## Build

```bash
cd /opt/PureCore
./build_extremely_minimal_squashfs.sh
```

The script applies `luckfox_pico_max_extremely_minimal_squashfs_defconfig`,
builds with Buildroot and writes the images to `buildroot/output/images/`:

- `boot.img` — kernel + DTB (4 MiB slot);
- `rootfs.img` — SquashFS root filesystem;
- `env.img` — fast-boot U-Boot environment;
- `uboot.img`, `idblock.img`, `download.bin` — unchanged bootloader files.

The kernel configuration is
`ext_tree/board/luckfox/config/linux-extremely-minimal.config`, and BusyBox is
built with `ext_tree/board/luckfox/config/busybox-minimal.config`.

Use the same Mask ROM / SocToolKit / `upgrade_tool` flashing procedure as for
the normal image (`docs/BUILD.md`).

## Staged validation

Each stage was flashed to the SBC and checked for PCM/DSD playback before the
next one:

1. **Kernel — non-audio peripherals:** LED, RTC, PWM/`REGULATOR_PWM`, MMC/SD,
   ext4/JBD2, FAT/VFAT/EXFAT, JFFS2, I2C char/compat/helper, SPI
   spidev/slave/miscdev, input evdev/leds and USB host xHCI/EHCI disabled.
2. **Kernel — accelerators and leftovers:** RKNPU (procfs/dma-heap), Rockchip
   DMA-BUF heaps and procfs, `SND_USB_HIFACE`, `USB_CONFIGFS_F_FS`, SquashFS
   zlib/zstd (only LZ4 kept); `DMA_SHARED_BUFFER` then has no consumers and is
   dropped automatically.
3. **Kernel — logging/debug:** `PRINTK`, `PRINTK_TIME`, `KALLSYMS`,
   `DYNAMIC_DEBUG`/`DYNAMIC_DEBUG_CORE`, `FIQ_DEBUGGER` and its console,
   `RK_CONSOLE_THREAD`.
4. **Root filesystem trim:** SquashFS rebuilt from 13.6 MiB to 5.2 MiB;
   removed `mc`, `nano`, `htop`, OpenSSH client, OpenSSL/libcrypto, GLib/GIO,
   libevent, libdaemon, libffi, libconfig, libtasn1, GMP, popt, dtc,
   uboot-tools, `buffer_daemon`, extra ALSA utilities. Network and Dropbear
   were still kept during diagnostics.
5. **Network/SSH last:** `INET`, `UNIX`, `PACKET`, `NETDEVICES`, `ETHERNET`,
   STMMAC/DWMAC, PHYLIB/PHY/RK630, MDIO/OF_MDIO, PCS_XPCS, PAGE_POOL and
   ETHTOOL_NETLINK disabled; `UBIFS_FS`/`MTD_UBI` and remaining
   `USB_F_FS`/`USB_FUNCTIONFS` disabled; rootfs rebuilt without Dropbear,
   network scripts, SSH keys and logs, with minimal BusyBox.

**Important:** when switching between the normal and minimal variants always remove `output/build/linux-custom` (as well as `output/target` and `output/build/busybox-*`): Buildroot does not notice a changed kernel config path and would otherwise keep the full kernel. The build scripts now remove it automatically.

**Note for rebuilds:** when switching Buildroot between the normal and minimal
BusyBox configurations, remove `output/build/busybox-*` and `output/target`
before rebuilding. Buildroot may otherwise reuse the stale BusyBox `.config`
(for example, without `/sbin/ip`), which breaks `ifup -a`.
`build_extremely_minimal_squashfs.sh` removes them automatically.

## What is removed / changed

### Kernel (`ext_tree/board/luckfox/config/linux-extremely-minimal.config`)

- **Network:** `CONFIG_NET` is kept only because `uac2_router` listens to
  `uac2` kobject uevents through a Netlink socket. `CONFIG_INET`,
  `CONFIG_PACKET`, `CONFIG_UNIX`, `CONFIG_NETDEVICES`, `CONFIG_ETHERNET`,
  `DWMAC_ROCKCHIP`, `ROCKCHIP_FEPHY`/`ROCKCHIP_PHY`, MDIO/PHYLIB, IPv6,
  wireless, PPP, netfilter and network filesystems are disabled. The board
  exposes no network interface and has no IP stack.
- **Logging:** `CONFIG_PRINTK`, `KALLSYMS`, dynamic debug and
  `FIQ_DEBUGGER` are disabled (`dmesg`/printk output absent).
- **Unused drivers/subsystems:** USB host controllers (xHCI/EHCI), FunctionFS,
  `SND_USB_HIFACE`, MMC, RTC, PWM, ext4/FAT/EXFAT/JFFS2/UBIFS, RKNPU, Rockchip
  DMA-BUF heaps, I2C/SPI/input extras and LED are disabled while UAC2/vendor
  gadget, `u_audio`, I2S/TDM audio, configfs, MTD SPI-NAND, block and
  SquashFS LZ4 support are kept.

### Root filesystem (`post-build-minimal.sh` / `busybox-minimal.config`)

- Built from `luckfox_pico_max_extremely_minimal_squashfs_defconfig`.
- Packages `dropbear`, `openssh`, `openssl`, `ifupdown`, `mc`, `nano`, `htop`,
  `libglib2`, `libevent`, `libdaemon`, `libffi`, `libconfig`, `libtasn1`,
  `gmp`, `popt`, `dtc`, `uboot-tools` and legacy `buffer_daemon` are removed;
  BusyBox network applets are disabled in `busybox-minimal.config`.
- Kept: `uac2_router`, `io`, ALSA library and the utilities required by the
  audio init scripts (`amixer`), plus minimal busybox with `getty`.
- `S99uac2_router` starts `uac2_router` with stdout/stderr redirected to
  `/dev/null`; no `/tmp/uac2_router.log` or `/tmp/usb-hotplug.log` is written.
- `/tmp` is an empty tmpfs, `/var/log` is empty, `syslogd`/`klogd` are absent;
  no daemon writes to RAM indefinitely.
- `/etc/inittab` has a silent `ttyS0` getty for recovery.

### Boot environment

U-Boot's `envf` imports only `mtdparts`/`bootcmd`-style variables from
`env.img` and ignores a `bootargs` variable in that image. The kernel uses the
DTS `/chosen` bootargs, which already contain
`snd_soc_core.prealloc_buffer_size_kbytes=1024 coherent_pool=2M` — those
parameters are required for the ALSA/I2S coherent DMA buffers.
`post-image-minimal-squashfs.sh` writes the fast-boot `env.img` and rebuilds
the SquashFS image without `www-data`, network directories or log files.

## Important limitations of SquashFS

- Root is read-only. `/etc/i2s.conf` (`MCLK=512/1024`, `MODE=pll/external`,
  `SUBMODE`, swap options) is baked into the image; changing it requires a
  rebuild/reflash. Runtime changes are possible only via writable overlays or
  direct sysfs writes (e.g. `mclk_multiplier`).
- No SSH and no network: use the UART console on `ttyS0` (115200 8N1) for
  recovery/debugging. There is no persistent logging.
- Firmware updates are performed through Mask ROM (BOOT button) with
  SocToolKit or `upgrade_tool`, not over the network.
- `uac2_router` still requires the minimal `CONFIG_NET`/Netlink core. Going to
  a full `CONFIG_NET=n` build requires adding a sysfs stream-state attribute in
  `u_audio.c` and rewriting the router from Netlink uevents to sysfs polling;
  that is a separate follow-up.

## Current status

The Extremely Minimal firmware is built and validated on the SBC: **PCM and
DSD playback work**, including the final networkless stage. Generated images:

- `boot.img` SHA-256: `a270b5e0dc2b2a1a8fdd5dd0b00208214c7a178be8e8353f303400b559096a8b`
- `rootfs.img` SHA-256: `3eee9b711c988f37f1246954167398337120d54dee29c9082192deea2196afbb`
- `env.img` SHA-256: `c6cfcff3c767b903bfdd77af2800a0601bfa61b8cf19674274f09225270a11c7`

The current rootfs build also includes the ASIO-priority arbitration change in
`uac2_router`; confirm it on hardware with Windows system sounds during ASIO
playback.
