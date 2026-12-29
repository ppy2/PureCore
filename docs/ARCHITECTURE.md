# PureCore 2.2 Architecture

> Русская версия: [ARCHITECTURE.ru.md](ARCHITECTURE.ru.md)

USB IDs: `0x1209:0x2468` (pid.codes, PureCore). Composite device
`USB\VID_1209&PID_2468`; child functions receive `&MI_xx`. The old VID/PID
`152A:8852` from the PureCore/XingCore project is not used in this project.

```
                 Windows 10/11 x64                         RV1106 (Linux 6.1)
 ┌───────────────────────────────────────────┐       ┌──────────────────────────┐
 │ Roon / HQP / ASIO host                    │       │ configfs composite gadget │
 │  ├─ WASAPI → usbaudio2.sys (in-box)       │ USB   │  ├─ Function A: UAC2 PCM  │
 │  └─ ASIO   → PureCoreASIO.dll (user mode) │======>│  └─ Function B: vendor raw│
 │                  │ WinUSB (in-box)         │  HS   │        (f_vendor/u_audio) │
 └──────────────────┼────────────────────────┘       └──────────┬───────────────┘
                    │ MS OS 1.0: WinUSB GUID                    │ arbitration
                    ▼                                           ▼
             vendor interface B                     existing I2S / DSD path
                                                        (uac2_router → FPGA/DSC2)
```

## Hardware

PureCore runs on both RV1106 variants used by LuckFox Pico Pro and Pico Max:

- **RV1106G2** (LuckFox Pico Pro) — 128 MB DDR3L;
- **RV1106G3** (LuckFox Pico Max) — 256 MB DDR3L.

The boards share the same form factor, pinout and 256 MB SPI NAND, so one
firmware image serves both. The DTS uses `compatible = "rockchip,rv1106"` and
has no fixed memory node: the RAM size is passed by U-Boot, and the single DDR
init blob (`rv1106_ddr_924MHz_v1.15.bin`) covers both capacities. With the full
UBIFS build, `MemTotal` is 229,588 kB on Pico Max (of 256 MB; about 12 MB used
at idle) and 99,636 kB on Pico Pro (of 128 MB). During DSD512 playback on Pico
Pro (`DSD_U32_LE` 705600 on card0 with the Raw capture card RUNNING) about
19 MB is in use and ~78 MB remains `MemAvailable`, with no XRUN. Hardware
validation: DSD512 playback has been confirmed on both Pico Max (G3) and Pico
Pro (G2).

The full build reserves 24 MB for the Rockchip DMA-BUF heap
(`rk_dma_heap_cma=24M`, used by camera/ISP/display/NPU/RGA, none of which
PureCore uses); it can be removed to free that RAM, and the Extremely Minimal
kernel does not reserve it.

## Components

- **Function A (UAC2)**: existing `f_uac2` + DSD patches from the PureCore
  project. Function A exposes two independent UAC2 audio functions with
  separate IADs, AudioControl/Streaming interfaces, Input Terminals and
  endpoints:
  - **8-channel PCM 7.1** — standard mask `0x63F`, up to 384 kHz; ISOC OUT
    requests are sized from `wMaxPacketSize × mult` (3072 bytes for the HS
    endpoint), so 8ch 352.8/384 works. Microsoft OS 2.0 jack descriptors
    (`T2_NrJacks`, `T2_J1_ChannelMapping`) provide the 7.1 channel mapping to
    Windows `usbaudio2.sys`. DSD remains stereo (alt2).
  - **Stereo PCM** — a separate 2-channel/32-bit function, 44.1–705.6/768 kHz,
    own Input Terminal with `bNrChannels=2`, `bmChannelConfig=0x3`, own AS
    interface and endpoint. Linux `snd-usb-audio` exposes one card with two
    playback PCM devices: `hw:N,0` (8-channel 7.1) and `hw:N,1` (stereo
    2-channel, 705.6/768 kHz); the 8-channel device does not auto-switch to
    stereo, so select the stereo device for those rates. `purecore-linux-setup.sh`
    installs an `alsa-card-profile` profile set/udev rule so PipeWire's normal
    mixer shows both outputs. Windows keeps the clean 8-channel endpoint for 7.1 (mixing 2- and
    8-channel altsettings in one AS interface made `usbaudio2.sys` drop all
    speaker configurations) and exposes the stereo function as a second
    playback device; Windows shows two devices — Stereo and 7.1. The function is registered as `uac2s` after the
    vendor function so existing interface/MS OS descriptor numbers stay put.
  Both are handled by stock `usbaudio2.sys` (WASAPI) / Linux `snd-usb-audio`,
  with no custom driver required.
- **Function B (vendor raw)**: class 0xFF interface, alt0 idle / alt1
  streaming; bulk OUT (audio) + bulk IN (status). Supports stereo DSD and
  2/4/6/8-channel 32-bit PCM up to 384 kHz for more than two channels
  (patch `linux_rv1106_multichannel.patch`). Implemented by the kernel
  gadget function `f_vendor.c` (patch `linux_rv1106_composite.patch`); it uses
  `u_audio` for the virtual ALSA capture card (`PureCoreRaw_Gadget`, sysfs
  `uac_cardN`). Control uses vendor control requests (see `PROTOCOL.md`).
- **WinUSB**: interface B declares Microsoft OS 1.0 descriptors (compatible ID
  `WINUSB`, extended property `DeviceInterfaceGUID =
  {4C1E9A72-6B3D-4F58-A2E7-9D0C5B8F1A36}`); Windows loads in-box `winusb.sys`
  without our INF. The descriptors are scoped to interface B only
  (`f->os_desc_table`); UAC2 remains on `usbaudio2.sys`.
- **PureCoreASIO.dll**: user-mode ASIO COM DLL (x64/x86), WinUSB transport:
  locate the device by `DeviceInterfaceGUID`, `SET_FORMAT` → alt1 → bulk OUT.
  PCM `ASIOSTInt32LSB` 44.1–768 kHz stereo and 2/4/6/8-channel PCM up to
  384 kHz when more than two channels are selected; native DSD
  `ASIOSTDSDInt8LSB1` DSD64–512 (44.1/48 families, stereo). No kernel-mode
  code or signature is required.
  Pacing is closed-loop via GET_STATUS: the vendor function reports
  `frames_consumed`/`queued_frames` of the ALSA capture ring, and the DLL
  estimates the consumption rate and adjusts its timer (target ~5 ms, ≥2 ASIO
  blocks).
- **Automatic routing**: `uac2_router` listens to `u_audio` uevents
  (`uac_cardN`, `STREAM_STATE=ON/OFF`) and switches I2S to the active function.
  Function A1 exposes 8ch PCM, A2 stereo PCM up to 768 kHz; function B
  exposes 2/4/6/8. A Windows 7.1 sequential channel test was verified to arrive in order as
  channels 0–7 (FL, FR, FC, LFE, BL, BR, SL, SR) on the I2S path. The router
  opens the active sysfs `channels` value and caps the I2S playback ring by
  bytes per frame; DSD alt2 and the vendor DSD path remain stereo. On I2S stop
  the driver asserts mute and clears the DMA ring (for DACs without a mute
  input) without sleeping work-cancel/mutex calls in the ALSA trigger. The vendor raw (ASIO) stream has priority over UAC2/WASAPI: while a Raw
  stream is active, a short UAC2 system-sound session is ignored and does not
  interrupt ASIO; UAC2 is selected only when no Raw stream is active (or after
  Raw stops). When the active card goes OFF while another card is still
  streaming, the router returns to the highest-priority one (Raw first);
  otherwise it stops I2S. For the vendor raw card, sysfs `rate` stores the raw
  bitrate (DSD bitrate), which the router uses to select `DSD_U32_LE` /
  LRCK = bitrate/32.

## Clocking

The device supports two mutually exclusive MCLK sources in one unified DTB:

- **Internal PLL** (default, jumper open): RV1106 GPLL generates 45.1584 or
  49.152 MHz at MCLK=1024x for the 44.1 and 48 kHz families.
- **External oscillators** (jumper GPIO4_C0 shorted to GND): fixed 45.1584 and
  49.152 MHz inputs selected by GPIO1_D1; the I2S driver uses the external
  clock parents and does not run PLL calibration.

GPIO4_C0 is pin 31 on the LuckFox Pico Pro/Max (1.8 V domain; GPIO4_C1 / pin 32
is spare, GND is pin 33). The jumper is read once by `rockchip_i2s_tdm`
during probe; `/sys/devices/platform/ffae0000.i2s/mclk_source` reports `pll`
or `external`, and `S94ioi2s` sets the SoC routing register accordingly.
The external clock enters on the I2S MCLK pin (GPIO2_A2, pin 26), while
GPIO1_D1 (pin 20) selects the 44.1/48 frequency domain. The full LuckFox Pico
MAX pin table and wiring instructions are in [`EXTERNAL-MCLK.md`](EXTERNAL-MCLK.md).

## Constraints

- One RV1106 UDC → one composite USB device, not two physical devices.
- Simultaneous WASAPI and ASIO playback is not possible; switching is done by
  stopping the active stream.
- WinUSB isoch on Windows 10 has limitations with variable isochronous packet
  sizes; the baseline is bulk with buffering and status flow control.
- Function A and Function B use different endpoint sets; verify the DWC3
  endpoint budget at stage 1.
