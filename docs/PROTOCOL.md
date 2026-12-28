# Function B vendor raw protocol (implemented baseline)

> Русская версия: [PROTOCOL.ru.md](PROTOCOL.ru.md)

Interface: vendor-specific (class 0xFF), **separate from UAC2** in the same
configuration. Implemented by the kernel gadget function `f_vendor.c`
(`functions/vendor.usb0`, ALSA card `PureCoreRaw_Gadget` / `uac_cardN`).

## Alt settings

| alt | Purpose | Endpoints |
|---|---|---|
| 0 | idle (default) | none |
| 1 | streaming | Bulk OUT (audio), Bulk IN (status) |

The stream is enabled with the standard `SET_INTERFACE(interface, alt=1)` and
disabled with `alt=0`. On enable, `u_audio` brings up the virtual ALSA capture
card and sends a `STREAM_STATE=ON` uevent on `uac_cardN`; `uac2_router`
automatically switches I2S to this source (same as UAC2).

## Control requests (bRequestType = 0x41 OUT / 0xC1 IN, wIndex = interface B)

| bRequest | Name | wValue | Data | Purpose |
|---|---|---|---|---|
| 0x10 | SET_FORMAT | `(fmt << 8) \| idx` | none | select format/rate; `fmt=0` PCM, `fmt=1` DSD |
| 0x11 | START | — | none | ack (stream is controlled by alt setting) |
| 0x12 | STOP | — | none | ack |
| 0x13 | GET_STATUS | — | IN 32 bytes | status (magic `PURE`, version, state, rate, format) |
| 0x14 | SET_CHANNELS | `2`, `4`, `6` or `8` | none | PCM channel count for the next SET_FORMAT (alt 0 only; default 2) |

`idx` tables:
- PCM (`fmt=0`): `0=44100, 1=48000, 2=88200, 3=96000, 4=176400, 5=192000,
  6=352800, 7=384000, 8=705600, 9=768000`;
- DSD (`fmt=1`): `0=2822400, 1=5644800, 2=11289600, 3=22579200,
  4=3072000, 5=6144000, 6=12288000, 7=24576000`.

For DSD, sysfs `rate` reports the bitrate (as in UAC2 DSD), while the ALSA
capture device opens at LRCK = bitrate/32; `uac2_router` performs BSWAP32 and
opens I2S in `DSD_U32_LE`. Important: `u_audio_start_capture()` must not
overwrite sysfs `rate` with the LRCK value — the vendor raw function uses
`raw_format_locked` (patch `linux_rv1106_raw_dsd_rate.patch`), otherwise the
router treats DSD as PCM.

`SET_CHANNELS` selects PCM width for the following `SET_FORMAT` and resets to
2 after that format request (and when alt 0 is selected). Multichannel PCM
(4/6/8 channels) is accepted up to 192 kHz; higher PCM rates are stereo only.
DSD is always stereo (8 bytes per LRCK frame), regardless of a previous PCM
channel selection.

## Audio stream (Bulk OUT)

- PCM: 2/4/6/8 interleaved channels, signed 32-bit little-endian;
  `4 * channels` bytes/frame. 4/6/8-channel PCM is limited to 192 kHz.
- DSD: stereo, 4 bytes MSB-first per channel (8 bytes/LRCK frame), as in
  UAC2 alt 2 (BSWAP32 on the router side).
- The device accepts 4096-byte bulk requests (16 in-flight); data goes into
  the virtual ALSA capture card; when its buffer fills, natural backpressure
  occurs (the host bulk transfer waits).

## Status (32 bytes, little-endian)

```
u32 magic;          // 0x50555245 'PURE'
u16 version;        // 2 (GET_STATUS v2 with queue telemetry)
u16 state;          // 0=idle, 1=streaming
u32 sample_rate;    // PCM Hz or DSD bits/s
u32 format;         // 0=PCM, 1=DSD
u32 frames_consumed;
u32 underruns;
u32 overruns;
u32 reserved;
```

GET_STATUS (version 2) via EP0 control IN (32 bytes):
- `state` bit0 = alt1 streaming, bit1 = capture ALSA substream running;
- `frames_consumed` = `appl_ptr` of the ALSA capture card (number of LRCK
  frames read by `uac2_router`, 32-bit wrapping counter);
- `queued_frames` (last field, formerly reserved) = capture ring fill in LRCK
  frames (`hw_ptr - appl_ptr` mod buffer_size).

`PureCoreASIO.dll` polls GET_STATUS in a separate thread every 20 ms,
estimates the actual consumption rate from the `frames_consumed` delta, and
applies phase/frequency corrections to pacing (target fill ~5 ms, minimum
2 ASIO blocks). This closes PC/I2S clock drift without changing the PCM/DSD
bitstream.

## UAC2 feedback target (sysfs)

For UAC2/adaptive playback the kernel feedback PI still adapts `pitch`
automatically to each host's USB clock. Its capture-fill setpoint can be set
by the router via `/sys/class/u_audio/uac_cardN/fb_target` (frames; `0` selects
the `buffer_size / 4` fallback). `uac2_router` reads playback
`snd_pcm_delay()` every 100 ms and raises `fb_target` when the I2S playback
ring is below 50% full, lowering it down to `2 * capture_batch_frames` when
above 87.5%. This closes the loop on the actual playback ring and keeps the
setpoint above the router's natural capture fill; the audio bitstream is
never modified. The vendor Raw/ASIO path does not use `fb_target` (it uses
GET_STATUS queue telemetry below).

## WinUSB (Windows)

Microsoft OS 1.0 descriptors are enabled for interface B:
- compatible ID: `WINUSB`, sub-compatible ID empty;
- extended property `DeviceInterfaceGUID` =
  `{4C1E9A72-6B3D-4F58-A2E7-9D0C5B8F1A36}` (REG_SZ);
- gadget configfs: `os_desc/use=1`, `b_vendor_code=0xcd`, `qw_sign=MSFT100`,
  config `c.1` linked to `os_desc/c.1`.

Windows automatically binds `winusb.sys` only to interface B (MI_02) without
an INF or test signing; UAC2 remains on `usbaudio2.sys`. Verified on Windows
10: `DeviceInterfaceGUID` is stored in `Device Parameters`, and the interface
is registered under `Control\DeviceClasses\{4C1E9A72-...}`.

Windows requests extended properties with `bmRequestType=0xC1` and
`wValue=0x0002` (interface number in the low byte); the patch
`linux_rv1106_os_desc_fix.patch` additionally accepts the spec variant
`0xC0`/high-byte-interface. After changing the OS descriptor, delete
`HKLM\SYSTEM\CurrentControlSet\Control\UsbFlags\120924680312`, otherwise
Windows will not re-read the OS descriptor.

## Implemented

- `PureCoreASIO.dll` (x64/x86): WinUSB open by DeviceInterfaceGUID,
  `SET_FORMAT`, `SET_INTERFACE alt1`, bulk OUT in 4096-byte chunks, stop via
  alt0; PCM 44.1–768 kHz and DSD64–512 verified with `asio_test.exe` and Roon
  (I2S `DSD_U32_LE`, DSD-on GPIO active).
- `DeviceInterfaceGUID` is registered automatically; ASIO registration:
  `win/install/install.bat` (HKLM\SOFTWARE\ASIO\PureCore ASIO + COM).

## Open questions (next stages)

- The separate bulk IN status endpoint is still reserved by the descriptor and
  not used.
- Remove/replace kernel debug messages before release.
