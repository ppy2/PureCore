# Экстремально минимальный вариант без сети на SquashFS

> English version: [EXTREMELY-MINIMAL-SQUASHFS.md](EXTREMELY-MINIMAL-SQUASHFS.md)

Все варианты прошивки собираются из одной универсальной ветки отдельными
скриптами. Репозиторий содержит **экстремально минимальную** прошивку
PureCore — максимально урезанный вариант для выделенного воспроизведения
USB → I2S/DSD. Он собран и проверен на железе последовательными этапами,
причём сеть и SSH отключены последними:

- корневая файловая система SquashFS только для чтения (LZ4, блоки 128K),
  около **4.9 МиБ**;
- нет Ethernet/WLAN/IP-стека и сетевых сервисов; удалены SSH, Dropbear,
  OpenSSL, `ifupdown` и сетевые апплеты BusyBox;
- нет логирования ядра и userspace в память или на носитель;
- для восстановления оставлен UART-логин на `ttyS0` (115200 8N1);
- быстрое boot-окружение `boot.img`/`env.img`.

Обычная прошивка в `master` не изменена; это отдельный вариант.

Аудиотракт не изменён: `uac2_router` по-прежнему открывает ALSA с
`SND_PCM_ACCESS_RW_INTERLEAVED` и использует `snd_pcm_readi()`/`snd_pcm_writei()`
(copy-user); mmap-транспорт не вносился. Приоритет у vendor Raw/ASIO перед
UAC2/WASAPI, поэтому короткие системные звуки Windows не прерывают активный
поток ASIO.

## Сборка

```bash
cd /opt/PureCore
./build_extremely_minimal_squashfs.sh
```

Скрипт применяет `luckfox_pico_max_extremely_minimal_squashfs_defconfig`,
собирает образ через Buildroot и кладёт результаты в
`buildroot/output/images/`:

- `boot.img` — ядро + DTB (слот 4 МиБ);
- `rootfs.img` — корневая SquashFS;
- `env.img` — fast-boot окружение U-Boot;
- `uboot.img`, `idblock.img`, `download.bin` — без изменений.

Конфигурация ядра —
`ext_tree/board/luckfox/config/linux-extremely-minimal.config`, BusyBox
собирается с `ext_tree/board/luckfox/config/busybox-minimal.config`.

Прошивка выполняется так же, как для обычного образа (Mask ROM /
SocToolKit / `upgrade_tool`, см. `docs/BUILD.ru.md`).

## Поэтапная проверка

Каждый этап прошивался на SBC и проверялся на воспроизведение PCM/DSD перед
следующим:

1. **Ядро — неаудио-периферия:** отключены LED, RTC, PWM/`REGULATOR_PWM`,
   MMC/SD, ext4/JBD2, FAT/VFAT/EXFAT, JFFS2, I2C char/compat/helper, SPI
   spidev/slave/miscdev, input evdev/leds и USB host xHCI/EHCI.
2. **Ядро — ускорители и остатки:** RKNPU (procfs/dma-heap), Rockchip
   DMA-BUF heaps/procfs, `SND_USB_HIFACE`, `USB_CONFIGFS_F_FS`, SquashFS
   zlib/zstd (оставлен только LZ4); после этого `DMA_SHARED_BUFFER` не имеет
   потребителей и отключается автоматически.
3. **Ядро — логирование/отладка:** `PRINTK`, `PRINTK_TIME`, `KALLSYMS`,
   `DYNAMIC_DEBUG`/`DYNAMIC_DEBUG_CORE`, `FIQ_DEBUGGER` с консолью,
   `RK_CONSOLE_THREAD`.
4. **Урезание rootfs:** SquashFS уменьшен с 13.6 МиБ до 5.2 МиБ; удалены
   `mc`, `nano`, `htop`, OpenSSH-клиент, OpenSSL/libcrypto, GLib/GIO,
   libevent, libdaemon, libffi, libconfig, libtasn1, GMP, popt, dtc,
   uboot-tools, `buffer_daemon`, лишние ALSA-утилиты. Сеть и Dropbear на
   время диагностики ещё оставлены.
5. **Сеть/SSH последними:** отключены `INET`, `UNIX`, `PACKET`, `NETDEVICES`,
   `ETHERNET`, STMMAC/DWMAC, PHYLIB/PHY/RK630, MDIO/OF_MDIO, PCS_XPCS,
   PAGE_POOL и ETHTOOL_NETLINK; `UBIFS_FS`/`MTD_UBI` и остатки
   `USB_F_FS`/`USB_FUNCTIONFS`; rootfs пересобран без Dropbear, сетевых
   скриптов, SSH-ключей и логов, с минимальным BusyBox.

**Важно:** при переключении между полным и минимальным вариантами всегда
удаляйте `output/build/linux-custom` (а также `output/target` и
`output/build/busybox-*`): Buildroot не замечает смену пути конфигурации ядра
и иначе оставит полное ядро. Скрипты сборки теперь делают это автоматически.

**Замечание для пересборки:** при переключении Buildroot между обычной и
минимальной конфигурацией BusyBox нужно удалять `output/build/busybox-*` и
`output/target`. Иначе Buildroot может использовать устаревший `.config`
BusyBox (например, без `/sbin/ip`), из-за чего не работает `ifup -a`.
`build_extremely_minimal_squashfs.sh` делает это автоматически.

## Что удалено / изменено

### Ядро (`ext_tree/board/luckfox/config/linux-extremely-minimal.config`)

- **Сеть:** `CONFIG_NET` оставлен только потому, что `uac2_router` слушает
  kobject-uevent через Netlink-сокет. Отключены `CONFIG_INET`, `CONFIG_PACKET`,
  `CONFIG_UNIX`, `CONFIG_NETDEVICES`, `CONFIG_ETHERNET`, `DWMAC_ROCKCHIP`,
  `ROCKCHIP_FEPHY`/`ROCKCHIP_PHY`, MDIO/PHYLIB, IPv6, wireless, PPP, netfilter
  и сетевые файловые системы. У платы нет сетевых интерфейсов и IP-стека.
- **Логирование:** отключены `CONFIG_PRINTK`, `KALLSYMS`, dynamic debug и
  `FIQ_DEBUGGER` (вывода `dmesg`/printk нет).
- **Лишние драйверы/подсистемы:** отключены USB-хост-контроллеры (xHCI/EHCI),
  FunctionFS, `SND_USB_HIFACE`, MMC, RTC, PWM, ext4/FAT/EXFAT/JFFS2/UBIFS,
  RKNPU, Rockchip DMA-BUF heaps, I2C/SPI/input-дополнения и LED; при этом
  сохранены UAC2/vendor-гаджет, `u_audio`, I2S/TDM, configfs, MTD SPI-NAND,
  block и SquashFS LZ4.

### Корневая файловая система (`post-build-minimal.sh` / `busybox-minimal.config`)

- Собирается из `luckfox_pico_max_extremely_minimal_squashfs_defconfig`.
- Удалены пакеты `dropbear`, `openssh`, `openssl`, `ifupdown`, `mc`, `nano`,
  `htop`, `libglib2`, `libevent`, `libdaemon`, `libffi`, `libconfig`,
  `libtasn1`, `gmp`, `popt`, `dtc`, `uboot-tools` и устаревший
  `buffer_daemon`; сетевые апплеты BusyBox отключены в
  `busybox-minimal.config`.
- Оставлены: `uac2_router`, `io`, библиотека ALSA и утилиты, нужные
  аудио-скриптам (`amixer`), а также минимальный busybox с `getty`.
- `S99uac2_router` запускает `uac2_router` с перенаправлением stdout/stderr в
  `/dev/null`; файлы `/tmp/uac2_router.log` и `/tmp/usb-hotplug.log` не
  создаются.
- `/tmp` — пустой tmpfs, `/var/log` пуст, `syslogd`/`klogd` отсутствуют; ни
  один демон не пишет в память неограниченно.
- В `/etc/inittab` добавлен тихий getty на `ttyS0` для восстановления.

### Загрузочное окружение

U-Boot `envf` импортирует из `env.img` только переменные вроде
`mtdparts`/`bootcmd` и игнорирует переменную `bootargs` в этом образе. Ядро
использует `chosen bootargs` из DTS, где уже есть
`snd_soc_core.prealloc_buffer_size_kbytes=1024 coherent_pool=2M` — эти
параметры нужны для coherent DMA-буферов ALSA/I2S.
`post-image-minimal-squashfs.sh` записывает fast-boot `env.img` и пересоздаёт
SquashFS без `www-data`, сетевых каталогов и логов.

## Важные ограничения SquashFS

- Корень только для чтения. `/etc/i2s.conf` (`MCLK=512/1024`,
  `MODE=pll/external`, `SUBMODE`, swap-опции) зашит в образ; для изменения
  нужна пересборка/перепрошивка. На лету можно менять только через sysfs
  (например, `mclk_multiplier`).
- Нет SSH и сети: для отладки/восстановления используется UART-консоль
  `ttyS0` (115200 8N1). Постоянного логирования нет.
- Прошивка обновляется через Mask ROM (кнопка BOOT) в SocToolKit или
  `upgrade_tool`, не по сети.
- `uac2_router` всё ещё требует минимального `CONFIG_NET`/Netlink. Для полного
  `CONFIG_NET=n` нужно добавить sysfs-атрибут состояния потока в `u_audio.c`
  и переписать роутер с Netlink-uevent на polling sysfs; это отдельный этап.

## Текущий статус

Экстремально минимальная прошивка собрана и проверена на SBC: **PCM и DSD
воспроизводятся**, включая финальный этап без сети. Полученные образы:

- `boot.img` SHA-256: `a270b5e0dc2b2a1a8fdd5dd0b00208214c7a178be8e8353f303400b559096a8b`
- `rootfs.img` SHA-256: `3eee9b711c988f37f1246954167398337120d54dee29c9082192deea2196afbb`
- `env.img` SHA-256: `c6cfcff3c767b903bfdd77af2800a0601bfa61b8cf19674274f09225270a11c7`

Текущая сборка rootfs также включает приоритет ASIO в арбитраже
`uac2_router`; проверить на железе системными звуками Windows во время
воспроизведения ASIO.
