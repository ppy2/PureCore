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

Use the Inno Setup installer `win/dist/PureCoreASIO-Setup-2.0.0.exe`
(built from `win/install/PureCoreASIO.iss`, see `win/install/README.md`).
It installs both DLLs to `C:\Program Files\PureCore ASIO`, registers the
COM in-proc servers (x64 and x86) and `HKLM\SOFTWARE\ASIO\PureCore ASIO`,
and unregisters them from Apps & Features. No kernel driver / test signing
is needed: Windows binds `winusb.sys` to MI_02 automatically via the gadget's
MS OS descriptors.

Manual alternative from an elevated prompt: run `win\install\install.bat`
(or `regsvr32 PureCoreASIO.dll` + `regsvr32 PureCoreASIO32.dll`). Remove
with `uninstall.bat`.

## Notes

- Host pacing is closed-loop: a background thread polls vendor `GET_STATUS`
  v2 queue telemetry (`frames_consumed`, `queued_frames`) every 20 ms and
  adjusts the ASIO timer (target fill ~5 ms, minimum 2 ASIO blocks).
- Only one source is active on I2S at a time: UAC2/WASAPI or vendor/ASIO.
  Starting one automatically switches the router; stopping it releases I2S.
