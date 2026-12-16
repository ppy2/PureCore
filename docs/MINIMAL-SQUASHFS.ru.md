# Минимальный вариант без сети на SquashFS

> English version: [MINIMAL-SQUASHFS.md](MINIMAL-SQUASHFS.md)

Ветка `minimal-squashfs` содержит максимально урезанную прошивку PureCore для
выделенного воспроизведения USB → I2S/DSD:

- корневая файловая система SquashFS только для чтения (LZ4, блоки 128K) с
  быстрой загрузкой через `boot.img`/`env.img`;
- нет Ethernet/WLAN/IP-стека и сетевых сервисов; удалены SSH, Dropbear,
  OpenSSL, `ifupdown` и сетевые апплеты BusyBox;
- нет логирования ядра и userspace в память или на носитель;
- для восстановления оставлен UART-логин на `ttyS0` (115200 8N1).

Обычная прошивка в `master` не изменена; это отдельный вариант.

Аудиотракт не изменён: `uac2_router` по-прежнему открывает ALSA с
`SND_PCM_ACCESS_RW_INTERLEAVED` и использует `snd_pcm_readi()`/`snd_pcm_writei()`
(copy-user); mmap-транспорт не вносился.

## Сборка

```bash
cd /opt/PureCore
./build_minimal_squashfs.sh
```

Скрипт применяет `luckfox_pico_max_minimal_squashfs_defconfig`, собирает образ
через Buildroot и кладёт результаты в `buildroot/output/images/`:

- `boot.img` — ядро + DTB (слот 4 МиБ);
- `rootfs.img` — корневая SquashFS;
- `env.img` — fast-boot окружение U-Boot;
- `uboot.img`, `idblock.img`, `download.bin` — без изменений.

Прошивка выполняется так же, как для обычного образа (Mask ROM /
SocToolKit / `upgrade_tool`, см. `docs/BUILD.ru.md`).

## Что удалено / изменено

### Ядро (`ext_tree/board/luckfox/config/linux-minimal.config`)

- **Сеть:** `CONFIG_NET` оставлен только потому, что `uac2_router` слушает
  kobject-uevent через Netlink-сокет. Отключены `CONFIG_INET`, `CONFIG_PACKET`,
  `CONFIG_UNIX`, `CONFIG_NETDEVICES`, `CONFIG_ETHERNET`, `DWMAC_ROCKCHIP`,
  `ROCKCHIP_FEPHY`/`ROCKCHIP_PHY`, IPv6, wireless, PPP, netfilter и сетевые
  файловые системы. У платы нет сетевых интерфейсов и IP-стека.
- **Логирование:** `CONFIG_PRINTK` и `CONFIG_FIQ_DEBUGGER` отключены (вывода
  `dmesg`/printk нет); dynamic debug и отладочные опции выключены. Размер
  zImage — около 1.8 МиБ вместо примерно 3.3 МиБ.
- **Лишние драйверы:** отключены USB-хост-контроллеры (xHCI/EHCI), FunctionFS,
  вспомогательные USB-audio host-драйверы, MMC, RTC, ext4/FAT/EXFAT/UBIFS,
  RKNPU и другие неаудио подсистемы; при этом сохранены UAC2/vendor-гаджет,
  `u_audio`, I2S/TDM, configfs, MTD SPI-NAND, block и SquashFS.

### Корневая файловая система

- Собирается из `luckfox_pico_max_minimal_squashfs_defconfig`.
- Удалены пакеты `dropbear`, `openssh`, `openssl`, `ifupdown` и устаревший
  `buffer_daemon`; сетевые апплеты BusyBox отключены в
  `busybox-minimal.config`.
- `S99uac2_router` запускает `uac2_router` с перенаправлением stdout/stderr в
  `/dev/null`; файлы `/tmp/uac2_router.log` и `/tmp/usb-hotplug.log` не
  создаются.
- `/tmp` — пустой tmpfs, `/var/log` пуст, `syslogd`/`klogd` отсутствуют; ни
  один демон не пишет в память неограниченно.
- В `/etc/inittab` добавлен тихий getty на `ttyS0` для восстановления.

### Загрузочное окружение

`post-image-minimal-squashfs.sh` записывает в fast-boot `env.img` параметры
`quiet loglevel=0 fastboot` и пересоздаёт SquashFS без `www-data`, сетевых
каталогов и логов.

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

Минимальная SquashFS-прошивка успешно собирается. Полученные образы:

- `boot.img` SHA-256: `acfbf8e31443a7d13402bbe3f3608efc2f8209abbe5ca22a7a3963737474a867`
- `rootfs.img` SHA-256: `62df02c0d2d18830fad0c84084698712591781cea004a3f4fc053424ec770ba1`
- `env.img` SHA-256: `9cf925b6e95e79292f35d350a5f4f87f99ec064f973b67f4a4def280fa05ab09`

Проверка на железе (PCM/DSD, UART-консоль, загрузка SquashFS) пока не
проводилась; считать образы проверенными для изделия до теста на SBC нельзя.
