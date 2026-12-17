# tools

> English version: [README.md](README.md)

- `PureCoreCPL.cpp`, `PureCoreCPL.rc`, `purecore.ico` — `PureCoreCPL.exe`,
  лёгкая панель управления и монитор в трее для `PureCoreASIO.dll`. Читает
  снимок телеметрии из разделяемой памяти, которую публикует драйвер, и сам
  никогда не открывает WinUSB-интерфейс.
- `build_win.sh` / `win/install/build_installer.sh` — помощники сборки и
  упаковки.

`PureCoreCPL.exe --tray` автоматически запускается ASIO-драйвером при старте
потока; значок в области уведомлений виден, пока идёт ASIO-поток.
`PureCoreCPL.exe --panel` открывается кнопкой Control Panel в ASIO-хосте
(`IASIO::controlPanel`) и из меню значка. В значке используется официальная
графика Steinberg ASIO-compatible; ASIO is a trademark and software of
Steinberg Media Technologies GmbH.

Язык интерфейса выбирается по языку интерфейса пользователя Windows: русская
Windows — русский, все остальные — английский. Для диагностики можно
переопределить выбор параметром `--lang=en` или `--lang=ru`.
