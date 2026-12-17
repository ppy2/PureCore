# Установщик PureCore ASIO для Windows

> English version: [README.md](README.md)

`PureCoreASIO.iss` собирает установщик Inno Setup `PureCoreASIO-Setup-2.1.0.exe`.
Он устанавливает user-mode WinUSB ASIO-драйвер:

- `PureCoreASIO.dll` (x64) и `PureCoreASIO32.dll` (x86) в
  `C:\Program Files\PureCore ASIO`;
- `PureCoreCPL.exe` — монитор в трее и панель управления (ярлык в меню «Пуск»).
- регистрирует COM in-proc серверы и `HKLM\SOFTWARE\ASIO\PureCore ASIO`
  через `regsvr32`;
- отменяет регистрацию обеих DLL при удалении (Apps & Features).

Драйвера ядра нет: композитный гаджет RV1106 предоставляет vendor-интерфейс
`MI_02` с дескрипторами MS OS 1.0, поэтому Windows автоматически привязывает
штатный `winusb.sys`. Test signing не требуется.

## Сборка

В Windows откройте `PureCoreASIO.iss` в Inno Setup 6 или выполните:

```bat
iscc PureCoreASIO.iss
```

В Linux (Inno Setup под Wine; пакеты Debian/Ubuntu: `make mingw-w64 wine`; префикс по умолчанию `$HOME/.wine-purecore`, переопределяется `WINEPREFIX`/`ISCC`):

```sh
./build_installer.sh
```

Результат — `win/dist/PureCoreASIO-Setup-2.1.0.exe` (исходники берутся из
`win/build/`; сначала выполните `make -C win/asio all`).
