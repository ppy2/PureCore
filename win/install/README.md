# PureCore ASIO Windows installer

> Русская версия: [README.ru.md](README.ru.md)

`PureCoreASIO.iss` builds the Inno Setup installer `PureCoreASIO-Setup-2.1.0.exe`.
It installs the user-mode WinUSB ASIO driver:

- `PureCoreASIO.dll` (x64) and `PureCoreASIO32.dll` (x86) into
  `C:\Program Files\PureCore ASIO`;
- `PureCoreCPL.exe` — tray monitor and control panel (Start menu shortcut).
- registers COM in-proc servers and `HKLM\SOFTWARE\ASIO\PureCore ASIO`
  via `regsvr32`;
- unregisters both DLLs on uninstall (Apps & Features).

There is no kernel-mode driver: the RV1106 composite gadget exposes the
vendor interface `MI_02` with MS OS 1.0 descriptors, so Windows binds the
in-box `winusb.sys` automatically. No test signing is required.

## Build

On Windows, open `PureCoreASIO.iss` in Inno Setup 6 or run:

```bat
iscc PureCoreASIO.iss
```

On Linux (Inno Setup installed under Wine; Debian/Ubuntu packages: `make mingw-w64 wine`; default prefix `$HOME/.wine-purecore`, override with `WINEPREFIX`/`ISCC`):

```sh
./build_installer.sh
```

Output goes to `win/dist/PureCoreASIO-Setup-2.1.0.exe` (sources are taken
from `win/build/`; run `make -C win/asio all` first).
