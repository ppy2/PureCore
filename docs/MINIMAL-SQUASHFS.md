# Minimal networkless SquashFS variant

> Русская версия: [MINIMAL-SQUASHFS.ru.md](MINIMAL-SQUASHFS.ru.md)

The `minimal-squashfs` branch contains an aggressively trimmed PureCore
firmware for dedicated USB → I2S/DSD playback:

- read-only SquashFS root filesystem (LZ4, 128K blocks) with a fast-boot
  `boot.img`/`env.img`;
- no Ethernet/WLAN/IP stack and no network services; no SSH, Dropbear,
  OpenSSL, `ifupdown` or BusyBox network applets;
- no kernel/user-space logging to RAM or storage;
- UART login remains on `ttyS0` (115200 8N1) for recovery only.

The normal `master` firmware is unchanged; this is a separate variant.

The audio path is unchanged: `uac2_router` still opens ALSA with
`SND_PCM_ACCESS_RW_INTERLEAVED` and uses `snd_pcm_readi()`/`snd_pcm_writei()`
(copy-user); no mmap transport was introduced.

## Build

```bash
cd /opt/PureCore
./build_minimal_squashfs.sh
```

The script applies `luckfox_pico_max_minimal_squashfs_defconfig`, builds with
Buildroot and writes the images to `buildroot/output/images/`:

- `boot.img` — kernel + DTB (4 MiB slot);
- `rootfs.img` — SquashFS root filesystem;
- `env.img` — fast-boot U-Boot environment;
- `uboot.img`, `idblock.img`, `download.bin` — unchanged bootloader files.

Use the same Mask ROM / SocToolKit / `upgrade_tool` flashing procedure as for
the normal image (`docs/BUILD.md`).

## What is removed / changed

### Kernel (`ext_tree/board/luckfox/config/linux-minimal.config`)

- **Network:** `CONFIG_NET` is kept only because `uac2_router` listens to
  `uac2` kobject uevents through a Netlink socket. `CONFIG_INET`,
  `CONFIG_PACKET`, `CONFIG_UNIX`, `CONFIG_NETDEVICES`, `CONFIG_ETHERNET`,
  `DWMAC_ROCKCHIP`, `ROCKCHIP_FEPHY`/`ROCKCHIP_PHY`, IPv6, wireless, PPP,
  netfilter and network filesystems are disabled. The board exposes no
  network interface and has no IP stack.
- **Logging:** `CONFIG_PRINTK` and `CONFIG_FIQ_DEBUGGER` are disabled
  (`dmesg`/printk output absent); dynamic debug and verbose debug choices are
  off. The kernel zImage is approximately 1.8 MiB instead of roughly 3.3 MiB.
- **Unused drivers:** USB host controllers (xHCI/EHCI), FunctionFS, USB audio
  host helper drivers, MMC, RTC, ext4/FAT/EXFAT/UBIFS, RKNPU and other
  non-audio subsystems are disabled while UAC2/vendor gadget, `u_audio`,
  I2S/TDM audio, configfs, MTD SPI-NAND, block and SquashFS support are kept.

### Root filesystem

- Built from `luckfox_pico_max_minimal_squashfs_defconfig`.
- Packages `dropbear`, `openssh`, `openssl`, `ifupdown` and the legacy
  `buffer_daemon` are removed; BusyBox network applets are disabled in
  `busybox-minimal.config`.
- `S99uac2_router` starts `uac2_router` with stdout/stderr redirected to
  `/dev/null`; no `/tmp/uac2_router.log` or `/tmp/usb-hotplug.log` is written.
- `/tmp` is an empty tmpfs, `/var/log` is empty, `syslogd`/`klogd` are absent;
  no daemon writes to RAM indefinitely.
- `/etc/inittab` has a silent `ttyS0` getty for recovery.

### Boot environment

`post-image-minimal-squashfs.sh` writes `quiet loglevel=0 fastboot` into the
fast-boot `env.img` and rebuilds the SquashFS image without `www-data`, network
directories or log files.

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

The minimal SquashFS firmware builds successfully. Generated images:

- `boot.img` SHA-256: `acfbf8e31443a7d13402bbe3f3608efc2f8209abbe5ca22a7a3963737474a867`
- `rootfs.img` SHA-256: `62df02c0d2d18830fad0c84084698712591781cea004a3f4fc053424ec770ba1`
- `env.img` SHA-256: `9cf925b6e95e79292f35d350a5f4f87f99ec064f973b67f4a4def280fa05ab09`

Hardware playback validation (PCM/DSD, UART console, squashfs boot) is still
pending; do not treat the images as production-verified until tested on the
SBC.
