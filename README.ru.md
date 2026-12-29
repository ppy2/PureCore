# PureCore 2.4.0 — USB-аудио интерфейс высокого разрешения

> English version: [README.md](README.md)

**Версия:** 2.4.0

PureCore превращает небольшую и недорогую плату Luckfox Pico Pro/Max
(RV1106G2/G3) с Linux в **USB → I2S/DSD** аудио-мост высокого разрешения.
Устройство воспроизводит PCM до 768 кГц и native DSD64–512 с побитовой
точностью — без FPGA/DSP-платы, без проприетарной прошивки USB-моста и без
проприетарных драйверов в Linux.

Получается компактный, чистый и дружелюбный к драйверам Hi-End мост из
доступных компонентов: небольшая Linux-плата, стандартное ядро, открытые
скрипты Buildroot и стандартные классы USB Audio.

## Возможности

- **USB Audio Class 2 (UAC2)** — Windows WASAPI без собственного драйвера
  (`usbaudio2.sys`); Linux ALSA через штатный `snd-usb-audio`.
- **Native DSD64–512** — и в Windows, и в Linux, без DoP.
- **Windows ASIO** — наш user-mode ASIO-драйвер `PureCoreASIO.dll` поверх
  штатного WinUSB; без драйвера ядра, подписи и `testsigning`.
- **PCM 44.1–768 кГц** в семействах 44.1 и 48 кГц; **DSD64–512** в обоих
  семействах.
- **Стерео и 8-канальный PCM (7.1)** — UAC2 предоставляет две независимые
  аудиофункции: устройство 8-канального PCM с маской 7.1 `0x63F`
  (jack-дескрипторы Microsoft OS 2.0, до 384 кГц; для Windows/WASAPI) и
  отдельное стерео PCM-устройство (2 канала, до 705.6/768 кГц; для Linux
  `snd-usb-audio`). Отдельная стереофункция сохраняет конфигурацию 7.1 в
  Windows. ASIO/WinUSB поддерживает 2/4/6/8 каналов, стерео до 768 кГц и
  многоканал до 384 кГц; DSD остаётся стерео. Проверено на железе: 8 каналов
  44.1/384 через UAC2, стерео 768 через вторую UAC2-функцию, последовательный
  тест 7.1 приходит по порядку (FL, FR, FC, LFE, BL, BR, SL, SR).
- **Автоматическая композитная маршрутизация** — UAC2/WASAPI и vendor/ASIO
  делят один выход I2S/DSD; приоритет у vendor/ASIO, поэтому короткие
  системные звуки Windows через WASAPI не прерывают активный поток ASIO.
- **Замкнутый пейсинг** — телеметрия очереди на устройстве синхронизирует ПК
  и I2S.
- **Монитор ASIO в трее** — во время потока значок в трее открывает панель
  диагностики: формат PCM/DSD, буфер, заполнение очереди и счётчики ошибок.
- **Опциональный внешний MCLK** — внутренний PLL уже звучит отлично; внешнее
  тактирование 45.1584/49.152 МГц — необязательное улучшение, выбираемое
  одним джампером.
- **Проверенная стабильность** — длительные сессии DSD512, ноль XRUN.
- **Открытый исходный код** — MIT для кода PureCore (сторонние компоненты
  сохраняют свои лицензии; см. [`THIRD_PARTY_LICENSES.ru.md`](THIRD_PARTY_LICENSES.ru.md)).

**Полезно знать:** native DSD в Windows требует PureCore ASIO; WASAPI работает
только с PCM. WASAPI и ASIO не могут одновременно передавать звук на I2S.
UAC2/WASAPI предлагает стерео (до 768 кГц) и 8-канальный 7.1 PCM (до
384 кГц); ASIO поддерживает 2/4/6/8 каналов до 384 кГц. DSD остаётся стерео. Многоканальный ЦАП для
самого моста не нужен — он выдаёт 8-канальный PCM на четыре DATA-линии I2S
(по два канала на линию) до 384 кГц.

## Как это работает

```
Windows / Linux хост → композитный USB-гаджет (UAC2 + vendor raw)
                      → uac2_router → I2S / DSD ЦАП (например, DSC2)
```

Архитектура и детали: [`docs/ARCHITECTURE.ru.md`](docs/ARCHITECTURE.ru.md).

## Быстрый старт

**Оборудование:** LuckFox Pico Pro (RV1106G2, 128 МБ DDR3L) или Pico Max
(RV1106G3, 256 МБ DDR3L) — платы имеют одинаковую распиновку и прошиваются
одним образом. Поддерживаются оба варианта, DSD512 проверен на обоих; цифры по
памяти и статус проверки
— в [`docs/ARCHITECTURE.ru.md`](docs/ARCHITECTURE.ru.md). Подключение USB,
I2S/DSD ЦАП.

**Сборка прошивки:**

```bash
./build_ubifs.sh
# или
./build_squashfs.sh
```

**Прошивка:** используйте `buildroot/output/images/boot.img` через SocToolKit
(Windows) или `upgrade_tool` (Linux). Полные инструкции по сборке, прошивке и
первому запуску — в [`docs/BUILD.ru.md`](docs/BUILD.ru.md).

**Windows-драйвер и инсталлятор:** `./build_win.sh` собирает
`PureCoreASIO.dll` (x64/x86) и `PureCoreASIO-Setup-2.4.0.exe` (см.
[`win/README.ru.md`](win/README.ru.md)).

После прошивки доступ по умолчанию:

```bash
ssh root@10.10.10.10   # пароль: purefox
```

## Внешнее тактирование

Режим внутреннего PLL по умолчанию уже обеспечивает отличное качество звука —
многие эксперты и слушатели оценивают его очень высоко, — поэтому внешнее
тактирование **опционально**. Если оно используется, поставьте джампер на
LuckFox Pico MAX **пин 31 (GPIO4_C0, 1.8 В)**: разомкнут = внутренний PLL,
замкнут на пин 33 (GND) = внешний MCLK. Полная таблица пинов, подключение и
проверка: [`docs/EXTERNAL-MCLK.ru.md`](docs/EXTERNAL-MCLK.ru.md). Режим
external реализован и задокументирован; проверка на железе ещё впереди.

## Документация

- [`docs/ARCHITECTURE.ru.md`](docs/ARCHITECTURE.ru.md) — архитектура,
  USB-функции, маршрутизация и ограничения.
- [`docs/BUILD.ru.md`](docs/BUILD.ru.md) — структура репозитория, сборка,
  прошивка и первый запуск.
- [`docs/EXTERNAL-MCLK.ru.md`](docs/EXTERNAL-MCLK.ru.md) — внешний MCLK,
  таблица пинов LuckFox Pico Pro/Max и джампер.
- [`docs/EXTREMELY-MINIMAL-SQUASHFS.ru.md`](docs/EXTREMELY-MINIMAL-SQUASHFS.ru.md) — **экстремально минимальный** вариант без сети на SquashFS (проверен на железе: PCM/DSD).
- [`docs/PROTOCOL.ru.md`](docs/PROTOCOL.ru.md) — vendor-протокол функции B.
- [`docs/PLAN.ru.md`](docs/PLAN.ru.md) — план реализации и история этапов.
- [`win/README.ru.md`](win/README.ru.md) — Windows ASIO-драйвер, тесты и
  установщик.
- [`linux/README.ru.md`](linux/README.ru.md) — native DSD в Linux через
  `snd-usb-audio`.
- [`CHANGELOG.ru.md`](CHANGELOG.ru.md) — история версий.

Английские оригиналы находятся рядом (`*.md`).

## Благодарности и лицензия

Особая благодарность Владимиру Алееву (https://github.com/aleev/ale-linux-rv1106)
за первоначальную идею и реализацию I2S на RV1106.

Собственный код PureCore — MIT, см. [`LICENSE`](LICENSE).
Windows ASIO-драйвер (`win/asio` без вендорного SDK) — GPL-3.0-or-later;
патчи ядра Linux — GPL-2.0; Buildroot и компоненты прошивки сохраняют свои
лицензии; Steinberg ASIO SDK используется по варианту GPLv3. См.
[`THIRD_PARTY_LICENSES.ru.md`](THIRD_PARTY_LICENSES.ru.md) и [`LICENSES/`](LICENSES/).
