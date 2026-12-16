# PureCore 2.1 — USB-аудио интерфейс высокого разрешения

> English version: [README.md](README.md)

**Версия:** 2.1.0

Встроенная Linux-система для Luckfox Pico PRO/MAX (RV1106), превращающая
плату в мост USB → I2S/DSD высокого разрешения. Версия 2.0 представила
**композитное USB-устройство** с двумя функциями: **Windows WASAPI без
собственного драйвера** через стандартный класс UAC2, **user-mode
ASIO-драйвер Windows** (`PureCoreASIO.dll`) поверх штатного WinUSB и
**native DSD в Linux** через стандартный драйвер ALSA USB-аудио.

- **USB ID:** `0x1209:0x2468` (pid.codes, "Hi-Resolution Audio Interface",
  владелец PureCore, MIT). Старый `152A:8852` не используется.
- **Функция A — UAC2 Audio:** штатный `usbaudio2.sys` в Windows → WASAPI (PCM
  44.1–768 кГц), собственный драйвер не требуется; штатный `snd-usb-audio` в
  Linux → ALSA PCM и native DSD64–512 через альтсеттинг 2 UAC2 (`DSD_U32_BE`).
- **Функция B — vendor raw (`f_vendor`):** штатный WinUSB (дескрипторы MS OS
  1.0) → **наш user-mode ASIO-драйвер** `PureCoreASIO.dll` → ASIO PCM S32_LE
  44.1–768 кГц + native DSD64–512. Для ASIO в Windows требуется этот
  user-mode драйвер, но драйвер ядра, подпись драйвера и `testsigning` не
  нужны.

## Что нового в 2.1

- Унифицированный DTB с обоими деревьями клоков: внутренний PLL и внешние
  45.1584 / 49.152 МГц; аппаратный джампер на GPIO4_C0 (пин 31 LuckFox Pico
  MAX) выбирает режим при загрузке, а драйвер сообщает его через sysfs
  `mclk_source`.
- Полная документация по внешнему MCLK с таблицей пинов LuckFox Pico MAX:
  [`docs/EXTERNAL-MCLK.ru.md`](docs/EXTERNAL-MCLK.ru.md). Внутренний PLL-режим,
  по отзывам многих экспертов, уже обеспечивает отличное звучание; внешнее
  тактирование — факультативная опция.

## Что нового в 2.0

- Композитный UAC2 + vendor raw USB-гаджет с автоматическим арбитражем
  `uac2_router` к существующему тракту I2S/DSD (побеждает последний активный
  источник; возврат при остановке активного потока).
- Windows: user-mode `PureCoreASIO.dll` через штатный `winusb.sys`; vendor-
  интерфейс (`MI_02`) привязывается автоматически через дескрипторы MS OS
  1.0. ASIO поддерживает PCM 44.1–768 кГц и native DSD64–512 в семействах
  44.1 и 48.
- Замкнутый пейсинг ASIO по телеметрии очереди `GET_STATUS` версии 2
  (`frames_consumed`, `queued_frames`) — без ухода таймера только на хосте.
- Linux-хост: native DSD через `snd-usb-audio` с обходом `quirk_alias` или
  патчем ядра, плюс универсальный установщик с подтверждением и определением
  загрузчика (`linux/tools/purecore-linux-setup.sh`).
- Исправление 48k-семейства native DSD для UAC2 alt2 на стороне гаджета
  (`linux_rv1106_dsd48_alt2.patch`) и батчевый RW-транспорт `uac2_router` для
  стабильного длительного воспроизведения DSD512.
- Документация на английском для международной аудитории; полная архитектура,
  протокол и план реализации в `docs/`.

## Оборудование

- **Цель:** Rockchip RV1106 (ARM Cortex-A7), Luckfox Pico PRO/MAX
- **Режим USB:** device/gadget (мост USB → I2S)
- **Аудиовыход:** I2S ЦАП / DSD-тракт (например, DSC2)
- **Максимальная частота:** PCM 768 кГц/32 бит и DSD512
- **Источник клока:** внутренний PLL RV1106 (по умолчанию) или внешние
  генераторы 45.1584 / 49.152 МГц, выбираемые аппаратным джампером на
  **GPIO4_C0 (пин 31 LuckFox Pico MAX, 1.8 В)**: разомкнут (внутренний
  pull-up) = внутренний PLL, замкнут на GND (пин 33) = внешний MCLK.
  GPIO4_C1 (пин 32) — свободный GPIO 1.8 В; GPIO1_D1 (пин 20) остаётся
  селектором частотного домена 44.1/48 и не должен использоваться для
  джампера. См. [`docs/EXTERNAL-MCLK.ru.md`](docs/EXTERNAL-MCLK.ru.md) —
  полная таблица пинов, подключение и проверка.

## Прецизионное тактирование

Прошивка может формировать аудиоклоки от внутреннего PLL RV1106 или от
внешних генераторов 45.1584 / 49.152 МГц, обеспечивая тайминг, сравнимый с
выделенными кварцевыми генераторами. Многие эксперты и слушатели отмечают,
что внутренний PLL-режим уже даёт неожиданно хорошее качество звука; поэтому
внешний MCLK — необязательное/факультативное улучшение, а не обязательное
условие качественного воспроизведения. Один унифицированный DTB содержит оба
дерева клоков; драйвер I2S читает джампер GPIO4_C0 при probe и сообщает
активный источник в `/sys/devices/platform/ffae0000.i2s/mclk_source` (`pll`
или `external`). `S94ioi2s` использует этот статус для настройки маршрутизации
клоков SoC.

## Поддерживаемые режимы

| Хост | Драйвер / транспорт | API | Форматы | Статус |
|------|---------------------|-----|---------|--------|
| Windows 10/11 | USB Audio 2.0 (штатный `usbaudio2.sys`) | WASAPI | PCM 44.1–768 кГц | Работает |
| Windows 10/11 | штатный WinUSB + user-mode `PureCoreASIO.dll` | ASIO | PCM 44.1–768 кГц + native DSD64–512 | Работает |
| Linux | `snd-usb-audio` (UAC2 alt2, quirk_alias / патч quirk) | ALSA | PCM + native DSD64–512 | Работает |

**Возможности:**

- Windows WASAPI PCM без собственного драйвера через стандартный класс USB
  Audio 2.0 (`usbaudio2.sys`).
- Windows ASIO PCM и native DSD64–512 через наш user-mode ASIO-драйвер
  `PureCoreASIO.dll` поверх штатного WinUSB, без драйвера ядра и test signing.
- Linux native DSD через UAC2 alt2 и quirk `snd-usb-audio`.
- Автоматическая маршрутизация между потоками UAC2/WASAPI и vendor/ASIO на
  I2S/DSD; одновременно активен только один источник.
- Замкнутое управление потоком ASIO по телеметрии очереди на устройстве.

**Ограничения:**

- В Windows native DSD требует PureCore ASIO; WASAPI без DLL ASIO работает
  только с PCM.
- UAC2/WASAPI и vendor/ASIO не могут одновременно передавать звук на I2S.
- 48k-семейство DSD через UAC2 alt2 требует патча прошивки
  `linux_rv1106_dsd48_alt2.patch` из этого дерева (пересобрать и прошить
  `boot.img`).
- Vendor-функция эксклюзивна для одного приложения-хоста одновременно.

## Доступ к системе

После прошивки устройство доступно по SSH для разработки и отладки:

- **IP-адрес:** `10.10.10.10`
- **Логин:** `root`
- **Пароль:** `purefox`

```bash
ssh root@10.10.10.10
# Password: purefox
```

### Доступные сервисы

- **SSH:** удалённая оболочка и передача файлов
- **uac2_router:** маршрутизатор USB-аудио → I2S с автоматическим выбором
  источника UAC2/vendor и обратной связью
- **buffer_daemon:** помощник мониторинга буфера в реальном времени
  (устаревший режим UAC2)
- **S98uac2 / S99uac2_router:** скрипты настройки гаджета и запуска роутера

<img width="400" height="600" alt="image" src="https://github.com/user-attachments/assets/83a82f51-19bb-4a88-975b-d6e05b4e3b74" />

## Структура репозитория

```
buildroot/               Исходники Buildroot для Luckfox/RV1106
ext_tree/                BR2_EXTERNAL: board/luckfox, configs, package, patches
  board/luckfox/         rootfs overlay, init-скрипты (S98uac2, S99uac2_router)
  configs/               luckfox_pico_max_defconfig, ..._squashfs_defconfig
  package/               uac2_router, buffer_daemon
  patches/               linux_rv1106*.patch (UAC2, f_vendor, composite OS, DSD raw, feedback, 48k alt2)
drivers/                 f_vendor.c (исходник для патча ядра)
build_ubifs.sh           сборка образа SPI NAND (UBIFS)
build_squashfs.sh        сборка squashfs-варианта
docs/                    ARCHITECTURE.md, PLAN.md, PROTOCOL.md, images/
win/                     Windows-сторона: user-mode ASIO DLL, тесты, утилиты, установщик
linux/                   Linux-хост: native-DSD quirk, конфиг modprobe, check/setup скрипты
```

## Сборка прошивки

Требования и команды следуют оригинальной сборке PureCore. Скрипты
`build_ubifs.sh` и `build_squashfs.sh` настраивают Buildroot через
`BR2_EXTERNAL=../ext_tree` и создают образы в `buildroot/output/images/`.

```bash
./build_ubifs.sh
# или
./build_squashfs.sh
```

Ручные шаги:

```bash
cd buildroot
make BR2_EXTERNAL=../ext_tree luckfox_pico_max_defconfig
make
```

Результат: `buildroot/output/images/boot.img` (ядро + DTB + rootfs для SPI
NAND).

## Прошивка устройства

Luckfox Pico Pro/Max поставляется с заводским тестовым образом. Пользователь
должен прошить прошивку PureCore во встроенную SPI NAND.

### Предварительные требования

1. **USB-драйверы Windows:** [RK DriverAssistant](https://files.luckfox.com/wiki/Omni3576/TOOLS/DriverAssitant_v5.13.zip)
2. **Утилита программирования:**
   - Windows: [SocToolKit](https://files.luckfox.com/wiki/Luckfox-Pico/Software/SocToolKit_v1.98_20240705_01_win.zip)
   - Linux: [upgrade_tool](https://wiki.luckfox.com/assets/files/upgrade_tool_v2.17-bfd48dcdba9fd8013872ca2abff19a8d.zip)

### Прошивка из Windows в SPI NAND

1. **Установите USB-драйверы**

   <img width="400" alt="Driver Installation" src="docs/images/rk-driver-assistant.png">

2. **Откройте SocToolKit от имени администратора**

   <img width="400" alt="SocToolKit Interface" src="docs/images/soctoolkit-rv1106.png">

3. **Подключите устройство в режиме Mask ROM**
   Удерживайте кнопку BOOT при подключении к ПК.

4. **Выберите прошивку и прошейте**
   Укажите `buildroot/output/images/boot.img` и нажмите Download.

   <img width="400" alt="Flashing Process" src="docs/images/soctoolkit-download.png">

### Прошивка из Linux в SPI NAND

1. **Проверьте подключение устройства**

   ```bash
   lsusb
   ```

   <img width="400" alt="Linux USB Detection" src="docs/images/linux-lsusb.png">

2. **Прошейте прошивку**

   ```bash
   sudo upgrade_tool uf buildroot/output/images/boot.img
   ```

   <img width="400" alt="Linux Flashing" src="docs/images/linux-upgrade.png">

### Примечания

- Сборка PureCore создаёт `boot.img` в `buildroot/output/images/`.
- Он содержит ядро, device tree и rootfs для загрузки с NAND.
- При прошивке убедитесь, что устройство в режиме Mask ROM (кнопка BOOT
  удерживается).

## Документация проекта

- [`docs/ARCHITECTURE.ru.md`](docs/ARCHITECTURE.ru.md) — архитектура
  композитного USB, функции, маршрутизация и ограничения.
- [`docs/PROTOCOL.ru.md`](docs/PROTOCOL.ru.md) — vendor-протокол функции B и
  транспорт WinUSB.
- [`docs/PLAN.ru.md`](docs/PLAN.ru.md) — план реализации и история этапов.
- [`win/README.ru.md`](win/README.ru.md) — сборка, тестирование и установка
  `PureCoreASIO.dll`.
- [`linux/README.ru.md`](linux/README.ru.md) — native DSD на Linux-хосте через
  `snd-usb-audio` (`quirk_alias` или патч ядра).
- [`CHANGELOG.ru.md`](CHANGELOG.ru.md) — история версий.

## Благодарности

Особая благодарность Владимиру Алееву (https://github.com/aleev/ale-linux-rv1106)
за первоначальную идею и реализацию I2S на RV1106.

## Лицензия

MIT (см. [`LICENSE`](LICENSE)).
