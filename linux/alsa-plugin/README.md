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
