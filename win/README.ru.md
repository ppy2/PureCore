# PureCore ASIO (WinUSB, user-mode)

> English version: [README.md](README.md)

`PureCoreASIO.dll` — наш **user-mode ASIO-драйвер**: он предоставляет
vendor-интерфейс композитного гаджета RV1106 (`VID_1209:PID_2468`, `MI_02`)
как ASIO-устройство без kernel-mode драйвера и без test signing:

- Устройство: штатный Windows `winusb.sys`, автоматически привязываемый через
  расширенные дескрипторы MS OS гаджета (`DeviceInterfaceGUID`).
- Транспорт: WinUSB bulk OUT в vendor-интерфейсе alt setting 1.
- Форматы: PCM стерео `ASIOSTInt32LSB` 44.1/48/88.2/96/176.4/192/352.8/384/
  705.6/768 кГц; native DSD стерео `ASIOSTDSDInt8LSB1` DSD64–512
  (2.8224–22.5792 МГц, семейства 44.1 и 48).

Помимо ASIO, штатный Windows UAC2 (`usbaudio2.sys`) показывает два устройства
воспроизведения композитного гаджета: **Stereo** (2 канала, до 705.6/768 кГц)
и **7.1** (8 каналов, до 384 кГц). В Windows нет слоя профилей, как в
PipeWire/PulseAudio; выбор нужного устройства воспроизведения и есть
Windows-аналог Linux-профилей. Не ожидайте, что 7.1-устройство переключится в
стерео на 768 кГц — для этого используйте устройство Stereo.

`PureCore ASIO` отдаёт 8 выходных каналов; PCM выше 384 кГц поддерживается
только в стерео. Некоторые хосты (включая Roon) даже при раскладке 2.0
открывают все 8 ASIO-каналов на 705.6/768 кГц. Драйвер принимает такие
буферы, но выше 384 кГц передаёт только каналы 0/1 (L/R); каналы 2–7
игнорируются, в `PureCoreAsio.log` пишется сообщение. Многоканальный PCM выше
384 кГц не поддерживается: до 384 кГц — многоканал, для 7.1 — отдельное
UAC2-устройство **7.1**.

## Сборка

В Linux с MinGW-w64 (`x86_64-w64-mingw32-g++-posix`,
`i686-w64-mingw32-g++-posix`), Wine и Inno Setup 6 драйвер и инсталлятор
собираются одним скриптом из корня репозитория:

```sh
./build_win.sh
```

Пакеты в Debian/Ubuntu: `make mingw-w64 wine`; заголовки ASIO SDK уже лежат в
`win/asio/sdk/`. Установите Inno Setup 6 в Wine (по умолчанию
`$HOME/.wine-purecore` или задайте `WINEPREFIX`/`ISCC`). В Windows DLL можно
собрать через MinGW-w64/MSYS2, а инсталлятор — нативно через Inno Setup 6.

Или по отдельности:

```sh
make -C win/asio all tests
sh win/install/build_installer.sh
```

Результаты в `win/build/`:
- `PureCoreASIO.dll` — ASIO-драйвер x64
- `PureCoreASIO32.dll` — ASIO-драйвер x86
- `asio_test.exe` — автономный smoke-тест ASIO (загружает DLL напрямую, без установки)
- `PureCoreASIO_mock.dll` — mock-транспорт для тестов в Wine
- `PureCoreCPL.exe` — панель управления / монитор в трее (телеметрия через разделяемую память)

## Smoke-тест (без регистрации)

Сначала остановите любое воспроизведение WASAPI (роутер переключает I2S на raw-
карту, когда ASIO открывает поток):

```powershell
.\asio_test.exe .\PureCoreASIO.dll pcm 2
.\asio_test.exe .\PureCoreASIO.dll pcm 2 768000 512
.\asio_test.exe .\PureCoreASIO.dll dsd 2 2822400 8192
.\asio_test.exe .\PureCoreASIO.dll dsd 2 22579200 8192
```

Лог: `%APPDATA%\PureCore\PureCoreAsio.log`.

## Установка для ASIO-хоста (Roon, foobar2000, REAPER, ...)

Используйте установщик Inno Setup `win/dist/PureCoreASIO-Setup-2.4.0.exe`
(собирается из `win/install/PureCoreASIO.iss`, см. `win/install/README.md`).
Он устанавливает обе DLL в `C:\Program Files\PureCore ASIO`, регистрирует
COM in-proc серверы (x64 и x86) и `HKLM\SOFTWARE\ASIO\PureCore ASIO`, а
также предусматривает удаление через «Приложения и возможности». Драйвер ядра /
test signing не требуются: Windows привязывает `winusb.sys` к MI_02
автоматически через MS OS-дескрипторы гаджета.

Ручная альтернатива из командной строки с правами администратора: запустить
`win\install\install.bat` (или `regsvr32 PureCoreASIO.dll` + `regsvr32
PureCoreASIO32.dll`). Удаление — `uninstall.bat`.

## Монитор в трее и панель управления

`PureCoreASIO.dll` при старте ASIO-потока запускает `PureCoreCPL.exe --tray`.
Пока идёт поток, в области уведомлений виден значок ASIO; двойной клик по нему
(или кнопка **Control Panel** в ASIO-хосте, которая вызывает
`IASIO::controlPanel()`) открывает окно состояния. После остановки потока
значок исчезает, а процесс в трее завершается через несколько секунд. В меню
значка: **Открыть панель**, **Открыть лог**, **Копировать диагностику**,
**Выход**. Язык интерфейса выбирается по языку Windows: русская Windows —
русский вариант, остальные — английский по умолчанию.

Панель — только диагностика: текущий формат PCM/DSD и частота, размер
ASIO-буфера и задержка, заполнение очереди гаджета, underruns/overruns/USB
errors, кадры и последняя ошибка. **Копировать диагностику** добавляет хвост
`%APPDATA%\PureCore\PureCoreAsio.log`. Утилита только читает снимок
разделяемой памяти, который публикует драйвер (WinUSB принадлежит ASIO-хосту);
она не обрабатывает звук и не влияет на bit-perfect PCM/DSD-тракт.

## Примечания

- Пейсинг хоста замкнутый: фоновый поток опрашивает vendor `GET_STATUS` v2
  телеметрию очереди (`frames_consumed`, `queued_frames`) каждые 20 мс и
  корректирует таймер ASIO (целевое заполнение ~5 мс, минимум 2 ASIO-блока).
- На I2S одновременно активен только один источник: UAC2/WASAPI или
  vendor/ASIO. Запуск одного автоматически переключает роутер; остановка
  освобождает I2S.
