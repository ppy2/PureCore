# PureCore ASIO (WinUSB, user-mode)

> Русская версия: [README.ru.md](README.ru.md)

`PureCoreASIO.dll` is our **user-mode ASIO driver**: it exposes the RV1106
composite gadget's vendor interface (`VID_1209:PID_2468`, `MI_02`) as an ASIO
device without any kernel-mode driver or test signing (Windows ASIO uses this
user-mode driver; WASAPI through stock UAC2 needs no custom driver):

- Device: Windows in-box `winusb.sys`, bound automatically through the
  gadget's MS OS extended descriptors (`DeviceInterfaceGUID`).
- Transport: WinUSB bulk OUT on vendor interface alt setting 1.
- Formats: PCM stereo `ASIOSTInt32LSB` 44.1/48/88.2/96/176.4/192/352.8/384/
  705.6/768 kHz; native DSD stereo `ASIOSTDSDInt8LSB1` DSD64–512
  (2.8224–22.5792 MHz, 44.1 and 48 families).

In addition to ASIO, stock Windows UAC2 (`usbaudio2.sys`) exposes two playback
devices from the composite gadget: **Stereo** (2 channels, up to 705.6/768 kHz)
and **7.1** (8 channels, up to 384 kHz). Windows has no card-profile layer like
PipeWire/PulseAudio; selecting the required playback device is the Windows
equivalent of the Linux profiles. Do not expect the 7.1 device to turn into
stereo at 768 kHz — use the Stereo device for that.

`PureCore ASIO` reports 8 output channels; PCM above 384 kHz is stereo-only.
Some hosts (including Roon) still open all 8 ASIO channels at 705.6/768 kHz
even with a 2.0 channel layout. The driver accepts those buffers but above
384 kHz transmits only channels 0/1 (L/R); channels 2–7 are ignored and a
message is written to `PureCoreAsio.log`. Multichannel PCM above 384 kHz is
not supported: use multichannel up to 384 kHz, or the separate UAC2 **7.1**
device for 7.1.

## Build

On Linux with MinGW-w64 (`x86_64-w64-mingw32-g++-posix`,
`i686-w64-mingw32-g++-posix`), Wine and Inno Setup 6, build both the driver
and installer with one script from the repository root:

```sh
./build_win.sh
```

Required packages on Debian/Ubuntu: `make mingw-w64 wine`; the ASIO SDK headers
are vendored in `win/asio/sdk/`. Install Inno Setup 6 into Wine (default
`$HOME/.wine-purecore` or set `WINEPREFIX`/`ISCC`). On Windows, DLLs can be
built with MinGW-w64/MSYS2 and the installer natively with Inno Setup 6.

Or build the driver and installer separately:

```sh
make -C win/asio all tests
sh win/install/build_installer.sh
```

Outputs in `win/build/`:
- `PureCoreASIO.dll` — x64 ASIO driver
- `PureCoreASIO32.dll` — x86 ASIO driver
- `asio_test.exe` — standalone ASIO smoke test (loads DLL directly, no install)
- `PureCoreASIO_mock.dll` — mock transport for Wine tests
- `PureCoreCPL.exe` — control panel / tray monitor (shared-memory telemetry)

## Smoke test (no registration)

Stop any WASAPI playback first (the router switches I2S to the raw card when
ASIO opens its stream):

```powershell
.\asio_test.exe .\PureCoreASIO.dll pcm 2
.\asio_test.exe .\PureCoreASIO.dll pcm 2 768000 512
.\asio_test.exe .\PureCoreASIO.dll dsd 2 2822400 8192
.\asio_test.exe .\PureCoreASIO.dll dsd 2 22579200 8192
```

Log: `%APPDATA%\PureCore\PureCoreAsio.log`.

## Install for an ASIO host (Roon, foobar2000, REAPER, ...)

Use the Inno Setup installer `win/dist/PureCoreASIO-Setup-2.4.0.exe`
(built from `win/install/PureCoreASIO.iss`, see `win/install/README.md`).
It installs both DLLs to `C:\Program Files\PureCore ASIO`, registers the
COM in-proc servers (x64 and x86) and `HKLM\SOFTWARE\ASIO\PureCore ASIO`,
and unregisters them from Apps & Features. No kernel driver / test signing
is needed: Windows binds `winusb.sys` to MI_02 automatically via the gadget's
MS OS descriptors.

Manual alternative from an elevated prompt: run `win\install\install.bat`
(or `regsvr32 PureCoreASIO.dll` + `regsvr32 PureCoreASIO32.dll`). Remove
with `uninstall.bat`.

## Tray monitor and control panel

`PureCoreASIO.dll` starts `PureCoreCPL.exe --tray` when an ASIO stream starts.
While ASIO is streaming, the ASIO logo icon is shown in the notification area;
double-click it (or use the host's **Control Panel** button, which calls
`IASIO::controlPanel()`) to open the status window. The icon disappears and the
tray process exits few seconds after the stream stops. The tray menu has
**Open panel**, **Open log**, **Copy diagnostics** and **Exit**. The interface
language follows the Windows user UI language: Russian Windows shows Russian,
all other systems show English by default.

The panel is read-only diagnostics: current PCM/DSD format and rate, ASIO
buffer size and latency, gadget queue fill, underruns/overruns/USB errors,
frames and last error. **Copy diagnostics** also appends the tail of
`%APPDATA%\PureCore\PureCoreAsio.log`. The utility only reads a shared-memory
snapshot published by the driver (the ASIO host owns WinUSB); it does not
process audio and does not affect the bit-perfect PCM/DSD path.

## Notes

- Host pacing is closed-loop: a background thread polls vendor `GET_STATUS`
  v2 queue telemetry (`frames_consumed`, `queued_frames`) every 20 ms and
  adjusts the ASIO timer (target fill ~5 ms, minimum 2 ASIO blocks).
- Only one source is active on I2S at a time: UAC2/WASAPI or vendor/ASIO.
  Starting one automatically switches the router; stopping it releases I2S.
