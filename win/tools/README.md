# tools

> Русская версия: [README.ru.md](README.ru.md)

- `PureCoreCPL.cpp`, `PureCoreCPL.rc`, `purecore.ico` — `PureCoreCPL.exe`, the
  lightweight control panel and tray monitor for `PureCoreASIO.dll`. It reads
  the shared-memory telemetry snapshot published by the driver and never opens
  the WinUSB interface itself.
- `build_win.sh` / `win/install/build_installer.sh` — build and packaging
  helpers.

`PureCoreCPL.exe --tray` is started automatically by the ASIO driver when a
stream starts; the notification-area icon is shown while ASIO is streaming.
`PureCoreCPL.exe --panel` is launched by the ASIO host Control Panel button
(`IASIO::controlPanel`) and from the tray menu. The icon uses the Steinberg
ASIO-compatible logo artwork; ASIO is a trademark and software of Steinberg
Media Technologies GmbH.

The interface language is chosen from the Windows user UI language: Russian
Windows uses Russian, all other languages use English. For diagnostics the
option `--lang=en` or `--lang=ru` overrides the automatic choice.
