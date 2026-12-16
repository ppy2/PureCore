# PureCore 2.0 — план реализации Composite + WinUSB ASIO

> English version: [PLAN.md](PLAN.md)

**Цель:** предоставить два независимых устройства в Windows без собственного
драйвера ядра и без test signing: стандартное устройство WASAPI через
`usbaudio2.sys` и ASIO-устройство через user-mode DLL + штатный WinUSB на
композитном гаджете RV1106.

**Архитектура:** один USB-контроллер RV1106 представляет одно композитное
USB-устройство с двумя функциями:
- Функция A: UAC2 Audio (PCM 44.1–768 кГц) → `usbaudio2.sys` → WASAPI;
- Функция B: vendor-specific raw-интерфейс (база: bulk OUT + bulk IN статус,
  опционально isoch) → дескрипторы MS OS 2.0 → WinUSB → `PureCoreASIO.dll` →
  ASIO PCM/DSD.
Обе функции подают звук в существующий тракт PureCore I2S/DSD; одновременно
активна только одна.

**Технологии:** RV1106 Linux 6.1 gadget configfs/FunctionFS, существующий
`uac2_router`/DSD-тракт, MinGW-w64 для user-mode ASIO DLL, WinUSB API, ASIO
SDK 2.3.1.

---

## Текущий контекст и ограничения

- У RV1106 один USB device controller (один UDC), поэтому «два USB-входа»
  означают одно композитное устройство с двумя функциями; Windows видит два
  функциональных устройства.
- Старый `PureCoreAudio.sys` не используется: его компонент ядра требовал
  подписи Microsoft и содержал блокирующий `StartDevice` (инцидент с
  зависанием удалённой машины). В новом репозитории нет кода ядра.
- USB ID проекта: **VID 0x1209 / PID 0x2468** (pid.codes, владелец PureCore,
  MIT). Использовать его в гаджете и документации; не использовать старый
  152A/8852. Для Linux-хоста (snd-usb-audio DSD raw) добавить quirk
  `DEVICE_FLG(0x1209, 0x2468, QUIRK_FLAG_DSD_RAW)` в `sound/usb/quirks.c` —
  либо использовать `quirk_alias` хоста, описанный в `linux/README.md`.
- Windows 10 19041 x64 (целевая машина) поддерживает WinUSB isoch/async API,
  но для базы выбран **bulk** как более предсказуемый в user-mode; isoch —
  отдельный spike/опция.
- WinUSB должен привязываться без нашего INF: через дескрипторы Microsoft OS
  2.0 (DeviceInterfaceGUID / compatible WinUSB). Это отдельный шаг проверки;
  если configfs не умеет per-interface OS descriptors, расширить дескрипторы
  гаджета вручную.
- Функция A сохраняет текущие дескрипторы/частоты UAC2; менять их минимально,
  чтобы не сломать WASAPI.
- Внутри гаджета нужен арбитраж: потоки WASAPI и ASIO не должны одновременно
  писать в I2S/DSD; одна функция активна, другая получает `busy` или молчит.

## Этап 0. Скелет репозитория (выполнено)

- Работа v2.0 велась в отдельной рабочей копии по образцу PureCore
  (`buildroot/`, `ext_tree/` с BR2_EXTERNAL, `drivers/`, `build_ubifs.sh`,
  `build_squashfs.sh`, `docs/`, `win/`, `linux/`) и интегрирована в
  репозиторий PureCore как версия 2.0.
- Прошивка собирается стандартными скриптами PureCore (`build_ubifs.sh` /
  `build_squashfs.sh`, `make BR2_EXTERNAL=../ext_tree luckfox_pico_max_defconfig`).
- USB ID в новом ext_tree: `0x1209:0x2468` (pid.codes, PureCore); Linux-host
  quirk и S98uac2 обновлены.
- Документы: `README.md`, `docs/PLAN.md`, `docs/ARCHITECTURE.md`,
  `docs/PROTOCOL.md`; настройка Linux-хоста в `linux/README.md`.
- Windows-сторона: `win/asio/` (user-mode ASIO DLL), `win/tests/`, `win/tools/`.

**Приёмка:** `git status` чистый, `git log` содержит начальный коммит;
`make BR2_EXTERNAL=../ext_tree luckfox_pico_max_defconfig` в `buildroot/`
выполняется без ошибок.

## Этап 1. Проверка возможностей RV1106 (read-only + решение)

1. Проверить число эндпоинтов UDC (dwc3) и помещается ли композитное
   устройство с двумя функциями: `ls /sys/class/udc`,
   `/sys/kernel/config/usb_gadget/*/ep*`, дерево `drivers/usb/gadget/udc/`.
2. Проверить наличие `CONFIG_USB_CONFIGFS_F_FS` / `usb_f_fs` и возможность
   смонтировать FunctionFS (`mount -t functionfs ...`) в текущем ядре
   Buildroot.
3. Проверить, как configfs-гаджет генерирует MS OS-дескрипторы (`os_desc`):
   можно ли привязать WinUSB compatible ID только к интерфейсу функции B, не
   затронув UAC2?
4. Проверить, как текущий тракт `uac2_router`/ALSA/DSD принимает PCM/DSD от
   второго источника (нужен ли отдельный ALSA substream или общее кольцо).

**Приёмка:** письменный отчёт `docs/SPIKE-RV1106.md` с выводами команд и
решением: FunctionFS или выделенная функция гаджета; bulk или isoch; схема
MS OS-дескрипторов или fallback.

## Этап 2. Композитный гаджет: UAC2 + пустая vendor-функция

1. Собрать/подготовить конфигурацию композитного гаджета: функция A
   (существующий UAC2) + функция B (FunctionFS vendor, bulk OUT + bulk IN,
   интерфейс 2). Добавить IAD для функции UAC2 и корректные значения
   bInterfaceNumber.
2. Проверить на Linux-хосте: `lsusb -t/-v`, дескрипторы конфигурации,
   эндпоинты; убедиться, что alt-настройки UAC2 не изменились.
3. Подключить к Windows 10: диспетчер устройств должен показать:
   - аудиоустройство UAC2 (WASAPI) — штатный `usbaudio2.sys`;
   - отдельную vendor-функцию (сначала «неизвестное устройство» или WinUSB).
   Убедиться, что WASAPI по-прежнему воспроизводит звук (без нашего драйвера
   ядра).

**Приёмка:** Windows видит два функциональных устройства; PureCore WASAPI
воспроизводит PCM 44.1/48/96/192/384/768 (проверить доступность); устройство не
отключается.

## Этап 3. Привязка функции B к WinUSB без нашего INF

1. Реализовать дескрипторы Microsoft OS 2.0 для интерфейса функции B
   (DeviceInterfaceGUID / WinUSB). Если configfs не может — добавить
   генерацию дескрипторов в код/скрипт гаджета.
2. Проверить в Windows: vendor-интерфейс автоматически получает `winusb.sys`;
   `pnputil /enum-devices` показывает устройство без Code 28/39 (без подписи и
   test mode).
3. Проверить открытие через `CreateFile` по DeviceInterfaceGUID из простого
   приложения WinUSB API.

**Приёмка:** функция B доступна из user-mode через WinUSB без установки
legacy INF, без `testsigning` и ошибок подписи; GUID стабилен между
переподключениями.

## Этап 4. Протокол функции B и интеграция аудиотракта (PCM)

1. Задокументировать протокол (`docs/PROTOCOL.md`): vendor control-запросы
   SET_FORMAT (частота, PCM/DSD), START/STOP, GET_STATUS; bulk OUT — сырые
   interleaved стерео 32-битные фреймы; bulk IN — счётчики статуса/потребления;
   обратное давление через NAK при заполнении кольца.
2. Реализовать приём bulk OUT в кольцевой буфер в userspace FunctionFS (или
   функции гаджета) и подачу в существующий тракт ALSA/I2S; реализовать
   арбитраж: открытие функции B останавливает/заглушает поток UAC2 (или
   возвращает busy), и наоборот.
3. Проверить на Linux-стенде: отправить WAV/тестовые фреймы и проверить I2S
   анализатором/BIFF/loopback; убедиться в bit-perfect (сравнить потоки).
4. Гонка: одновременные попытки WASAPI и ASIO → один поток получает отказ,
   другой работает; переключение без перезагрузки Windows.

**Приёмка:** PCM 44.1–768 кГц проходит через функцию B на I2S bit-perfect;
переключение частот работает; счётчики Q/underrun корректны; конфликтов нет.

## Этап 5. User-mode ASIO DLL (транспорт WinUSB)

1. В `win/asio/` распаковать заголовки ASIO SDK и создать новый проект
   `PureCoreAsio` (COM-сервер из старого `win/asio`, но с транспортом WinUSB).
2. Реализовать транспорт WinUSB: открытие интерфейса, control-запросы, bulk
   OUT, чтение статуса IN, пейсинг `bufferSwitch` по числу потреблённых
   устройством фреймов (аналогично `WAIT_PLAYED`, но user-mode с таймаутами;
   асинхронные WinUSB-транзакции, без бесконечных ожиданий).
3. Собрать DLL x64/x86 (MinGW), `regsvr32`, проверить консольным `asio_test`
   (mock transport + реальный WinUSB) и в Roon.
4. Проверить PCM 44.1–768 кГц bit-perfect, смену частот на лету, stop/start.

**Приёмка:** Roon воспроизводит PCM через «PureCore ASIO (WinUSB)» без ошибок
и пропусков; `asio_test` проходит PCM-тесты; лог пишется в
`%APPDATA%\PureCore\PureCoreAsio.log`.

## Этап 6. Native DSD в функции B и ASIO DLL

1. Добавить DSD-формат в протокол: DSD64/128/256/512 (2.8224–22.5792 МГц),
   упаковка как в существующем тракте (4 MSB-first байта на 32-битное слово
   канала, L/R 8 байт на LRCK-фрейм); ASIO `ASIOSTDSDInt8LSB1` с реверсом
   битов на стороне DLL.
2. Включить FPGA DSD-тракт (alt/DSD routing) для функции B в гаджете;
   проверить уровень/спектр на DSC2 и сравнить с эталоном.
3. Проверить DSD64–512 в Roon/HQP, переключение PCM↔DSD, stop/start.

**Приёмка:** bit-perfect DSD до DSD512; спектр/уровень совпадают с эталоном;
PCM-тракт не деградировал.

## Этап 7. Надёжность, производительность, упаковка

1. Стресс: длительный прогон (несколько часов) PCM 768k и DSD512; отслеживать
   счётчики underrun/overrun/USB error; измерить CPU/IRQ и тепловое поведение
   RV1106.
2. Проверить hot-plug, suspend/resume Windows, смену частот, повторные
   open/close ASIO, отсутствие зависаний PnP (таймауты везде).
3. Собрать установщик: `regsvr32` для DLL (x64/x86), проверить привязку
   WinUSB, README пользователя; без драйверов ядра и test signing.
4. Проверить на чистой Windows 10/11 без ранее установленного PureCoreAudio.

**Приёмка:** приёмочный прогон 2+ часа без ошибок; установка на чистую систему
без test signing; пользовательская документация.

## Риски и открытые вопросы

- **WinUSB isoch vs bulk:** если WinUSB не даёт нужного контроля над
  переменным размером изохронного пакета/feedback, остаться на bulk с
  достаточной буферизацией; задержка будет выше TUSBAudio, но bit-perfect
  сохраняется. Проверить на этапах 1/5.
- **Дескрипторы MS OS 2.0 в композитном устройстве:** configfs `os_desc`
  может быть общим на устройство; если нельзя нацелить на один интерфейс,
  генерировать дескрипторы вручную/патчить гаджет и проверить, что usbaudio2
  не получает WinUSB-compatible ID.
- **FunctionFS + UAC2 одновременно:** проверить, что композитный configfs
  допускает f_uac2 + f_fs и эндпоинтов достаточно (UAC2: iso OUT + fb IN;
  raw: bulk OUT + bulk IN).
- **Арбитраж и задержка переключения:** UAC2 и raw делят один тракт I2S/DSD;
  чётко определить поведение при одновременном открытии (busy/stop).
- **DSD512 на bulk:** ~45 Мбит/с; проверить стабильность и буферизацию на
  Windows 10 и отсутствие пропусков под нагрузкой.
- **Функция A:** оставлять ли DSD alt setting 2 в UAC2 (WASAPI он не нужен);
  сначала оставить как есть, чтобы не изменить поведение usbaudio2.
