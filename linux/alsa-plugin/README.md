# PureCore Linux ALSA raw bulk plugin (PCM + native DSD)

> Русская версия: [README.ru.md](README.ru.md)

A userspace ALSA PCM plugin that plays directly through the PureCore
**Function B vendor bulk interface** (interface 2, class `0xFF`), the same
protocol used by `win/asio/PureCoreASIO.dll`. It is the Linux counterpart of
the Windows ASIO path:

- no kernel driver, no VID/PID quirk, no `snd-usb-audio` DSD patch needed;
- bulk OUT instead of UAC2 isochronous `bInterval=1` transfers, so the
  RV1106 gadget services a few hundred completions/s instead of ~8000
  microframe interrupts/s;
- closed-loop pacing via `GET_STATUS` v2 (`frames_consumed` / `queued_frames`)
  every 20 ms, target queue 5 ms (`time_fill_ms`);
- bit-perfect PCM `S32_LE`, 2/4/6/8 channels, 44.1–768 kHz
  (multichannel up to 384 kHz);
- native DSD64–512 in both 44.1 and 48 families, stereo, via ALSA
  `DSD_U32_BE` (preferred, matches UAC2 raw/Mem) and `DSD_U32_LE`
  (byte-swapped to the same wire words). ALSA LRCK rates are
  88200/96000/176400/192000/352800/384000/705600/768000. This is the same
  native-DSD model as Windows ASIO (`ASIOSTDSDInt8LSB1` → MSB-first wire
  bytes): no DoP de-packing is done, the player must output native DSD.
  Function B `SET_FORMAT fmt=1` selects the DSD bitrate index.

## Build and install

Dependencies: `libasound2-dev`, `libusb-1.0-0-dev`, `pkg-config`, C compiler.

```bash
cd linux/alsa-plugin
make
sudo ./purecore-alsa-install.sh
```

The installer copies `libasound_module_pcm_purecore_raw.so` into the ALSA
plugin directory, installs the udev rule `60-purecore-raw.rules`
(`1209:2468`, `GROUP="audio"`, `TAG+="uaccess"`) and documentation. No kernel
changes are made.

Add the PCM definition to `~/.asoundrc` or `/etc/asound.conf` (sample in
`purecore_raw.conf`):

```
pcm.purecore_raw {
    type purecore_raw
    time_fill_ms 5
    hint {
        show on
        description "PureCore Raw USB bulk (PCM 44.1-768 kHz)"
    }
}
```

## Usage

```bash
aplay -D purecore_raw -f S32_LE -r 44100 -c 2 file.wav
aplay -D purecore_raw -f S32_LE -r 768000 -c 2 file.wav
aplay -D purecore_raw -f S32_LE -r 384000 -c 8 file.wav
# native DSD (file.raw is interleaved stereo DSD_U32_BE, 4 bytes/channel/LRCK)
aplay -D purecore_raw -f DSD_U32_BE -r 88200 -c 2 -t raw file.raw
aplay -D purecore_raw -f DSD_U32_BE -r 705600 -c 2 -t raw file.raw
```

MPD/squeezelite: select the ALSA PCM device `purecore_raw`. The plugin is a
userspace PCM (not a sound card), so players that enumerate only kernel ALSA
cards (some Roon setups) may not list it; use a player that accepts an ALSA
PCM name.

Keep `snd-usb-audio` loaded: it owns the UAC2 interfaces (the UAC2 cards may
appear in the mixer but should stay idle), while the plugin claims only the
vendor interface 2 via libusb. The device-side `uac2_router` gives vendor Raw
priority and switches I2S automatically when alt 1 is selected.

## Tests (no hardware required)

Set `PURECORE_RAW_TRANSPORT=mock` to use the simulated transport (virtual
clock, backpressure, `GET_STATUS` telemetry). Set
`PURECORE_RAW_MOCK_DUMP=/path/file.raw` to save the bytes the plugin would send
over bulk OUT; this is used to verify bit-exact PCM and ring wrap-a-round.

```bash
PURECORE_RAW_TRANSPORT=mock aplay -D purecore_raw -f S32_LE -r 192000 -c 2 /dev/zero
```

## Protocol notes

See `docs/PROTOCOL.md`. The plugin mirrors the transport in
`win/asio/win_device.cpp`:

- `SET_CHANNELS` (`0x14`) for 4/6/8-channel PCM, `SET_FORMAT` (`0x10`) with
  format/rate index, alt setting 1 for streaming, alt 0 for idle;
- bulk OUT packets up to 4096 bytes, aligned to the frame size (4080 bytes
  for 6-channel 24-byte frames);
- 20 ms `GET_STATUS` feedback loop and playback clock used to pace the ALSA
  hardware pointer and keep the device capture ring near the target fill.

## Limitations

- Playback only; capture is not implemented.
- Native DSD only (no DoP de-packing); stereo only for DSD.
- One stream/device per process (libusb claim of interface 2); concurrent
  open fails until the first player closes it.
- Requires permissions for `/dev/bus/usb` (udev rule).

## Supported Linux systems

The installer builds the plugin natively for the current architecture:
**x86_64, aarch64/arm64, armv7l/armv6l (Raspberry Pi 32-bit), i686, riscv64,
ppc64le** and other Linux architectures with a C toolchain. It detects the
distribution and installs build dependencies automatically:

| Distribution family | Detected IDs / examples | Package manager / packages |
|---|---|---|
| Debian family | Debian, Ubuntu, Raspberry Pi OS, Armbian, Linux Mint, Pop!_OS, Kali, Devuan | `apt-get`: `build-essential pkg-config libasound2-dev libusb-1.0-0-dev` |
| Fedora/RHEL family | Fedora, RHEL, CentOS, Rocky, AlmaLinux, Oracle Linux, Nobara | `dnf`/`yum`: `gcc make pkgconf-pkg-config alsa-lib-devel libusb1-devel` (fallback `pkgconfig`) |
| Arch family | Arch, Manjaro, EndeavourOS, Garuda | `pacman`: `base-devel pkgconf alsa-lib libusb` |
| openSUSE family | openSUSE Leap/Tumbleweed, SLES | `zypper`: `gcc make pkg-config alsa-devel libusb-1_0-devel` |
| Alpine family | Alpine, postmarketOS | `apk`: `build-base pkgconf alsa-lib-dev libusb-dev` |
| Void Linux | Void | `xbps-install`: `base-devel pkgconf alsa-lib-devel libusb-devel` |
| Gentoo | Gentoo, Funtoo | `emerge` |
| Clear Linux | Clear Linux | `swupd` bundles |
| Buildroot/Yocto/custom | embedded/Linux SBC without package manager | uses existing toolchain/headers, otherwise prints the package list |

SBC/ARM notes:
- **Raspberry Pi OS 32-bit (armhf) and 64-bit (arm64)**, **Armbian**,
  **Raspberry Pi OS Lite**, **Ubuntu Server for ARM**, **Manjaro ARM**,
  **Fedora ARM**, **Arch Linux ARM**, **Alpine on ARM** are covered by the
  same native build; the plugin selects the architecture's ALSA plugin
  directory (`/usr/lib/arm-linux-gnueabihf/alsa-lib`,
  `/usr/lib/aarch64-linux-gnu/alsa-lib`, `/usr/lib/alsa-lib`, etc.).
- On minimal SBC images install the `libasound2-dev`/`libusb-1.0-0-dev`
  equivalents first (or run the installer normally; it installs them).
- No kernel change, no device-tree change and no `snd-usb-audio` quirk is
  needed; only user-space libraries and a udev rule for `1209:2468`.
- On systems without udev (some Buildroot/Alpine setups), grant the audio
  user access to `/dev/bus/usb` manually or run the player as root.
- NixOS is not auto-installed (immutable `/nix/store`); build it in an FHS
  environment or package it with nixpkgs.

Installer options:
```bash
sudo ./purecore-alsa-install.sh              # deps + build + install
./purecore-alsa-install.sh --check           # environment/state summary
sudo ./purecore-alsa-install.sh --no-deps    # use existing toolchain only
sudo ./purecore-alsa-install.sh --no-config  # do not write ALSA config
sudo ./purecore-alsa-install.sh --dry-run    # show plan
sudo ./purecore-alsa-install.sh --uninstall  # remove plugin/udev/config
```

## Performance: why the bridge is the preferred path

Playback through the `PureCoreBridge` virtual card (the snd-aloop bridge) is
**faster and lighter than playing directly to the kernel UAC2 card**, not just
a compatibility workaround:

- direct `hw:CARD=Audi,DEV=1` uses the USB Audio Class 2 isochronous endpoint
  with `bInterval=1`: one USB transaction every 125 us, ~8000 interrupt events
  per second on both the host and the RV1106, causing periodic CPU spikes;
- the bridge forwards through the vendor bulk interface (Function B): bulk
  transfers up to 4096 bytes, closed-loop flow control via `GET_STATUS` v2
  every 20 ms, hundreds of transactions per second, no isochronous feedback;
- result: lower host and RV1106 CPU load, smoother CPU graphs, same bit-exact
  PCM and native DSD payload, but with loopback/plugin buffer latency.

Use the bridge (заглушка) as the normal high-quality Linux playback path when
its latency is acceptable; direct kernel UAC2 remains useful for compatibility
and for applications that cannot be pointed at the bridge.

## Hardware-like Loopback device (snd-aloop)

The installer also builds `/usr/bin/purecore-loopback-bridge` and installs a
systemd service `purecore-loopback.service` plus `/etc/modules-load.d/purecore-loopback.conf`.
It loads the ALSA kernel module `snd-aloop`, so the standard **Loopback** sound
card appears as a normal hardware output in mixers and players (HQPlayer, MPD,
PipeWire, etc.). The card is named `PureCoreBridge`; HQP shows `PureCore Bridge`
via a small LD_PRELOAD name shim installed with the bridge.

How it works:
- the card id is `PureCoreBridge` (`options snd-aloop id=PureCoreBridge`), so it is
distinguishable in players/mixers; it has two Loopback PCM devices and **both**
  `DEV=0` and `DEV=1` are supported (the bridge pairs each playback device with
  the opposite capture device);
- an application opens `hw:CARD=PureCoreBridge,DEV=0` or `DEV=1`; the bridge
  reads the paired capture side, mirrors the
  application's format/rate/channels, and forwards the stream bit-for-bit to
  `purecore_raw` (which uses the vendor bulk interface, not UAC2 isochronous);
- supported: PCM `S32_LE` (and `S16_LE`/`S24_LE` widened to `S32_LE`),
  2/4/6/8 channels, 44.1–768 kHz; native DSD `DSD_U32_BE` and `DSD_U32_LE`,
  stereo, DSD64–512 (LRCK 88.2–705.6 / 96–768 kHz), no DoP;
- the bridge only opens the USB device while a Loopback playback is active,
  so direct `purecore_raw` use still works when nothing is playing to Loopback.

HQPlayer: choose the `PureCore Bridge` device in the ALSA Device list (either
entry works; `DEV=0` and `DEV=1` both play), or put
`device="hw:CARD=PureCoreBridge,DEV=0"` in `~/.hqplayer/settings.xml`. HQP sees
it as a hardware card with native DSD. The installer also adds an LD_PRELOAD
name shim and an HQPlayer desktop override so HQP shows `PureCore` / `Bridge`
instead of the kernel`s fixed `Loopback` shortname. The bridge
warns about `snd_hctl`/mixer only if switching via a custom PCM; for Loopback
there is a normal hardware control interface.

Disable the loopback support at install time with `--no-loopback`. The
`--uninstall` option removes the bridge binary, service and module-load file.
