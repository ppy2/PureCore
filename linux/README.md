# PureCore on a Linux host: native DSD through the standard `snd-usb-audio` driver

> Русская версия: [README.ru.md](README.ru.md)

## What this provides

A Linux host (Roon, HQPlayer, MPD, `aplay`, and any ALSA player) sees
**Function A (UAC2)** as a regular ALSA card and can play **native DSD64–512**
through alt setting 2 (RAW_DATA) without:

- a custom kernel driver;
- a userspace daemon/ASIO bridge;
- the Function B vendor interface (it remains for Windows ASIO).

Function A already exposes UAC2 alt setting 2 with
`bmFormats = UAC2_FORMAT_TYPE_I_RAW_DATA` (see `f_uac2.c` in
`ext_tree/patches/linux_rv1106.patch`). Linux `snd-usb-audio` supports such
alt settings, but only when `QUIRK_FLAG_DSD_RAW` is set for the device (or its
quirk alias). Stock kernels do not have this flag for VID:PID `1209:2468`,
so one of the two options below is required.

## ALSA raw bulk plugin (userspace, no kernel changes)

`linux/alsa-plugin/` provides `pcm.purecore_raw` (type `purecore_raw`), a
userspace ALSA PCM plugin that talks to Function B (vendor bulk) directly via
libusb, like the Windows ASIO driver. It bypasses UAC2 isochronous transfers
(~8000 device IRQ/s) and needs no kernel patch or VID/PID quirk. Current
status: **PCM S32_LE 2/4/6/8ch 44.1–768 kHz + native DSD64–512 via DSD_U32_BE/LE**
(no DoP de-packing).
See [alsa-plugin/README.md](alsa-plugin/README.md) and the Russian version
[alsa-plugin/README.ru.md](alsa-plugin/README.ru.md).

## Option 1 (no kernel rebuild): `quirk_alias`

`snd-usb-audio` provides the `quirk_alias` parameter, which substitutes the
USB ID only for quirk lookup. Aliasing to vendor `152a` (Thesycon,
`QUIRK_FLAG_DSD_RAW`) enables native DSD on an unpatched kernel.

### Universal installer (recommended)

`purecore-linux-setup.sh` is a single self-contained POSIX-shell script:
`install`, `uninstall` and `check` are built in; no companion scripts or
downloads are needed.

```bash
sudo sh linux/tools/purecore-linux-setup.sh install
# preview the plan without making changes:
sudo sh linux/tools/purecore-linux-setup.sh install --dry-run
```

What `install` does:

- **`snd-usb-audio` built as a module** — installs
  `/etc/modprobe.d/snd-usb-audio-purecore.conf` with
  `options snd-usb-audio quirk_alias=12092468:152a8852`, then attempts to
  reload the module; if it is busy, it asks for a reboot.
- **`snd-usb-audio` built into the kernel** — `modprobe.d` does not apply to
  built-in drivers. The script detects the active boot loader (GRUB via
  `/etc/default/grub` + `update-grub`/`grub-mkconfig`/`grub2-mkconfig`,
  `grubby` on Fedora/RHEL, `kernelstub`, systemd-boot entries,
  `/boot/firmware/cmdline.txt` or `/boot/cmdline.txt` on Raspberry Pi),
  prints a warning with the exact files/command, **asks for explicit `[y/N]`
  confirmation**, and only after `y`/`yes` creates backups in
  `/var/backups/purecore-linux-quirk/` and edits the kernel command line.
- **No interactive terminal / answer `N`** — the boot loader is not touched;
  the script prints manual instructions and exits with status 3.
- **Boot loader not recognized** — likewise no changes; manual instructions
  are printed and the script exits with status 3.

Boot-loader edits are recorded in `/etc/purecore-linux-quirk.state`.
The reverse operation also prints a warning and asks for confirmation
(`--dry-run` makes no changes):

```bash
sudo sh linux/tools/purecore-linux-setup.sh uninstall
```

If you prefer the manual option for a module build:

```bash
sudo install -D -m 0644 linux/modprobe.d/snd-usb-audio-purecore.conf \
    /etc/modprobe.d/snd-usb-audio-purecore.conf
sudo modprobe -r snd-usb-audio && sudo modprobe snd-usb-audio
```

File contents:

```
options snd-usb-audio quirk_alias=12092468:152a8852
```

For a built-in `snd-usb-audio`, add this to the boot loader command line:

```
snd_usb_audio.quirk_alias=12092468:152a8852
```

Verify that the parameter is actually applied:

```bash
cat /sys/module/snd_usb_audio/parameters/quirk_alias
dmesg | grep -iE 'quirk alias|PureCore|1209|2468'
```

## Option 2 (recommended for custom kernels / upstream): quirk patch

The patch adds a line to `quirk_flags_table` in `sound/usb/quirks.c`:

```c
DEVICE_FLG(0x1209, 0x2468, /* PureCore USB Hi-Resolution Audio */
           QUIRK_FLAG_DSD_RAW),
```

File: `linux/patch/0001-ALSA-usb-audio-add-PureCore-1209-2468-QUIRK_FLAG_DSD_RAW.patch`.

```bash
cd /path/to/linux
patch -p1 < /path/to/PureCore/linux/patch/0001-ALSA-usb-audio-add-PureCore-1209-2468-QUIRK_FLAG_DSD_RAW.patch
# rebuild the kernel/snd-usb-audio module and load it
```

The patch is based on Linux 6.1 context (Rockchip 6.1 and nearby mainline 6.x
trees). On another version it will apply with an offset when lines shift; if
the context changed, simply insert the two `DEVICE_FLG` lines into
`quirk_flags_table` next to the other `QUIRK_FLAG_DSD_RAW` entries.

## Verifying on the Linux host

```bash
lsusb -d 1209:2468 -v | sed -n '/AudioStreaming/,+8p'
cat /proc/asound/cards
grep -n -E 'dsd|DSD|Format:|Rates:|Altset|Endpoint' /proc/asound/card*/stream0
```

Expected: the DSD format appears in `stream0`:

```
Format: DSD_U32_BE
```

(for the RAW_DATA alt setting 2), and the `Rates:` list contains
88200/176400/352800/705600 and, after the firmware update,
96000/192000/384000/768000.

Also run:

```bash
sh linux/tools/purecore-linux-setup.sh check
```

Test with `aplay` (ALSA must accept the format; replace `/dev/zero` with a real
DSD stream if desired):

```bash
aplay -l
aplay --dump-hw-params -D hw:0,0 -f DSD_U32_BE -r 88200 -c 2 /dev/zero
```

(Use the card number from `aplay -l`. For Roon/HQPlayer, select the PureCore
ALSA device and enable native DSD rather than DoP if the player does not
switch the format automatically.)

## Two PCM devices: 7.1 and stereo 768 (firmware 2.4.0+)

The composite UAC2 device is one ALSA card with two playback PCM devices:

- `hw:N,0` / `USB Audio` — 8-channel 7.1;
- `hw:N,1` / `USB Audio #1` — stereo 2-channel, 44.1–705.6/768 kHz.

The 8-channel output does not switch to stereo at high rates; select the
stereo device for 705.6/768 kHz (`aplay -D hw:N,1 file.wav`).

`purecore-linux-setup.sh install` installs a custom `alsa-card-profile`
profile set and udev rule so PipeWire exposes both outputs in the normal
mixer (`PureCore 7.1`, `PureCore Stereo 768`, and combined
`PureCore 7.1 + Stereo 768`), plus a PipeWire drop-in allowing
705.6/768 kHz clock rates. Restart the user audio session after install:

```bash
systemctl --user restart wireplumber pipewire pipewire-pulse
```

`uninstall` removes these host files.

These profiles belong to PipeWire/PulseAudio (ALSA Card Profile), not to
ALSA itself. On a bare-ALSA system the cards/PCM devices are already visible
directly in `aplay -l` as `hw:N,0` (8ch) and `hw:N,1` (stereo); the profile
set, udev rule and PipeWire drop-in are simply ignored (and skipped when
`alsa-card-profile` is not installed). Native DSD on bare ALSA still uses
the `snd-usb-audio` quirk installed by the same script.

## Data format and compatibility

- UAC2 alt2 carries raw DSD: stereo, 4 bytes per channel per LRCK frame,
  most-significant byte first (MSB-first).
- Linux `DSD_U32_BE` produces exactly this byte order in memory, so no byte
  swap is needed on the Linux host.
- The gadget accepts raw DSD in the `u_audio` capture card, and `uac2_router`
  performs its existing `BSWAP32` conversion to `DSD_U32_LE` for I2S — that
  verified path is unchanged.
- PCM over alt1 is unchanged; Linux sees PCM and DSD on the same device
  (different alt settings), and `snd-usb-audio` performs the switching.

## Device firmware

- **DSD64–512 (44.1 family, LRCK 88200/176400/352800/705600)** works on the
  current firmware: alt2 already converts LRCK to the DSD bit rate.
- **DSD64–512 (48 family, LRCK 96000/192000/384000/768000)** requires the
  `ext_tree/patches/linux_rv1106_dsd48_alt2.patch` patch (adds the 48k rates
  to the alt2 conversion in `u_audio.c`). It is already added to
  `BR2_LINUX_KERNEL_PATCH` in the defconfig; rebuild with `./build_ubifs.sh`
  and flash `buildroot/output/images/boot.img`.
  Without this patch, 48k-DSD on alt2 is not converted to the bit rate and
  `uac2_router` treats it as PCM.

## Why not Function B / ASIO on Linux?

Function B (vendor raw, bulk OUT) is our workaround for the lack of native
DSD in Windows WASAPI. On Linux, the standard ALSA UAC2 path with alt2
supports native DSD natively, so players do not need an ASIO bridge. The
vendor interface remains available for exclusive use by the Windows side
(`PureCoreASIO.dll`). If Function B control from Linux is needed later, that
would be a separate userspace ALSA plugin/daemon; it is not needed for
standard Linux playback.

## Troubleshooting

- No `DSD_U32_BE` in `stream0`: verify that `quirk_alias` is visible in
  `/sys/module/snd_usb_audio/parameters/quirk_alias`, that the module was
  reloaded or the system rebooted, and that `snd-usb-audio` is not built in
  without the kernel command-line parameter. `dmesg` should contain
  `applying quirk alias 1209:2468 -> 152a:8852` (or
  `quirk_flags ... for device 1209:2468`).
- The device appears in `lsusb` but there is no card in `/proc/asound/cards`:
  check `dmesg | grep -i snd`, and ensure UAC2 alt0/alt1/alt2 is not occupied
  by another function (only one is active at a time: UAC2 or vendor raw).
- 48k-DSD does not appear or plays as PCM: check that the firmware includes
  `linux_rv1106_dsd48_alt2.patch` (`dmesg | grep -E 'DSD mode|DSD recheck'`;
  for 96000 it should print `96000 Hz → 3072000 Hz`) and check `sysfs rate` on
  `uac_card1` during streaming.
- If a player supports only DoP, enable native DSD (ALSA `DSD_U32_BE`) in it —
  DoP is neither required nor used by this device.
