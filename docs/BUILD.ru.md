# Сборка и прошивка PureCore

> English version: [BUILD.md](BUILD.md)

## Структура репозитория

```
buildroot/               исходники Buildroot для Luckfox/RV1106
ext_tree/                BR2_EXTERNAL: board/luckfox, configs, package, patches
  board/luckfox/         rootfs overlay, init-скрипты (S98uac2, S99uac2_router)
  configs/               luckfox_pico_max_defconfig, ..._squashfs_defconfig
  package/               uac2_router, buffer_daemon
  patches/               linux_rv1106*.patch (UAC2, f_vendor, composite OS, DSD raw, feedback, feedback target/closed loop, 48k alt2, MCLK, multichannel, длина isoc-запросов, stop-фикс I2S, вторая UAC2 стерео-функция)
drivers/                 f_vendor.c (исходник для патча ядра)
build_ubifs.sh           сборка образа SPI NAND (UBIFS)
build_squashfs.sh        сборка squashfs-варианта
docs/                    архитектура, сборка, внешний MCLK, протокол, план, images
win/                     Windows-сторона: user-mode ASIO-драйвер, тесты, утилиты, установщик
linux/                   Linux-хост: native-DSD quirk, конфиг modprobe, check/setup скрипты
```

## Сборка прошивки

Требования и команды соответствуют оригинальной сборке PureCore. Скрипты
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

Luckfox Pico Pro/Max поставляется с заводским тестовым образом. Прошейте
прошивку PureCore во встроенную SPI NAND.

### Предварительные требования

1. **USB-драйверы Windows:** [RK DriverAssistant](https://files.luckfox.com/wiki/Omni3576/TOOLS/DriverAssitant_v5.13.zip)
2. **Утилита программирования:**
   - Windows: [SocToolKit](https://files.luckfox.com/wiki/Luckfox-Pico/Software/SocToolKit_v1.98_20240705_01_win.zip)
   - Linux: [upgrade_tool](https://wiki.luckfox.com/assets/files/upgrade_tool_v2.17-bfd48dcdba9fd8013872ca2abff19a8d.zip)

### Прошивка из Windows в SPI NAND

1. **Установите USB-драйверы**

   <img width="400" alt="Driver Installation" src="images/rk-driver-assistant.png">

2. **Откройте SocToolKit от имени администратора**

   <img width="400" alt="SocToolKit Interface" src="images/soctoolkit-rv1106.png">

3. **Подключите устройство в режиме Mask ROM**
   Удерживайте кнопку BOOT при подключении к ПК.

4. **Выберите прошивку и прошейте**
   Укажите `buildroot/output/images/boot.img` и нажмите Download.

   <img width="400" alt="Flashing Process" src="images/soctoolkit-download.png">

### Прошивка из Linux в SPI NAND

1. **Проверьте подключение устройства**

   ```bash
   lsusb
   ```

   <img width="400" alt="Linux USB Detection" src="images/linux-lsusb.png">

2. **Прошейте прошивку**

   ```bash
   sudo upgrade_tool uf buildroot/output/images/boot.img
   ```

   <img width="400" alt="Linux Flashing" src="images/linux-upgrade.png">

### Примечания

- Сборка PureCore создаёт `boot.img` в `buildroot/output/images/`.
- Он содержит ядро, device tree и rootfs для загрузки с NAND.
- При прошивке убедитесь, что устройство в режиме Mask ROM (кнопка BOOT
  удерживается).

## Windows-драйвер и инсталлятор

User-mode ASIO-драйвер (`PureCoreASIO.dll`, x64 и x86) и инсталлятор Inno
Setup собираются одним скриптом из корня репозитория:

```bash
./build_win.sh
```

Скрипт выполняет `make -C win/asio all` и `win/install/build_installer.sh` и
создаёт `win/build/PureCoreASIO.dll`, `win/build/PureCoreASIO32.dll`,
`win/build/PureCoreCPL.exe` и `win/dist/PureCoreASIO-Setup-2.4.0.exe`.

Зависимости в Debian/Ubuntu:

```bash
sudo apt install make mingw-w64 wine
```

- MinGW-w64 даёт `x86_64-w64-mingw32-g++-posix` и
  `i686-w64-mingw32-g++-posix`;
- Wine нужен для запуска компилятора Inno Setup 6; установите Inno Setup 6 в
  Wine-префикс и используйте стандартный `$HOME/.wine-purecore` либо задайте
  `WINEPREFIX`/`ISCC`, например:
  `WINEPREFIX=$HOME/.wine-purecore ISCC=$HOME/.wine-purecore/drive_c/InnoSetup6/ISCC.exe ./build_win.sh`;
- заголовки ASIO SDK уже лежат в `win/asio/sdk/`, скачивать SDK не нужно;
- в Windows DLL можно собрать через MinGW-w64/MSYS2, а инсталлятор — нативно
  через Inno Setup 6 (`iscc win\install\PureCoreASIO.iss`), предварительно
  положив DLL в `win/build/`; `build_win.sh` предназначен для Linux/WSL.

## Первый запуск и доступ к системе

После прошивки устройство доступно по SSH для разработки и отладки:

- **IP-адрес:** `10.10.10.10`
- **Логин:** `root`
- **Пароль:** `purefox`

```bash
ssh root@10.10.10.10
# Password: purefox
```

Доступные сервисы:

- **SSH** — удалённая оболочка и передача файлов
- **uac2_router** — маршрутизатор USB-аудио → I2S с автоматическим выбором
  источника UAC2/vendor и обратной связью
- **buffer_daemon** — устаревший помощник мониторинга буфера UAC2
- **S98uac2 / S99uac2_router** — скрипты настройки гаджета и запуска роутера

См. также: [`ARCHITECTURE.ru.md`](ARCHITECTURE.ru.md),
[`EXTERNAL-MCLK.ru.md`](EXTERNAL-MCLK.ru.md),
[`PROTOCOL.ru.md`](PROTOCOL.ru.md), [`PLAN.ru.md`](PLAN.ru.md),
[`../linux/README.ru.md`](../linux/README.ru.md),
[`../win/README.ru.md`](../win/README.ru.md).
