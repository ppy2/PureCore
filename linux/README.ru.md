# PureCore на Linux-хосте: native DSD через стандартный драйвер `snd-usb-audio`

> English version: [README.md](README.md)

## Что это даёт

Linux-хост (Roon, HQPlayer, MPD, `aplay` и любой ALSA-плеер) видит
**функцию A (UAC2)** как обычную ALSA-карту и может воспроизводить **native
DSD64–512** через альтсеттинг 2 (RAW_DATA) без:

- собственного драйвера ядра;
- userspace-демона/ASIO-моста;
- vendor-интерфейса функции B (он остаётся для Windows ASIO).

Функция A уже предоставляет UAC2 alt setting 2 с
`bmFormats = UAC2_FORMAT_TYPE_I_RAW_DATA` (см. `f_uac2.c` в
`ext_tree/patches/linux_rv1106.patch`). Linux `snd-usb-audio` поддерживает
такие alt-настройки, но только при установленном `QUIRK_FLAG_DSD_RAW` для
устройства (или его quirk alias). В стоковых ядрах этого флага для VID:PID
`1209:2468` нет, поэтому необходим один из двух вариантов ниже.

## ALSA-плагин raw bulk (userspace, без изменений ядра)

`linux/alsa-plugin/` предоставляет `pcm.purecore_raw` (тип `purecore_raw`) —
пользовательский PCM-плагин ALSA, работающий с Function B (vendor bulk)
напрямую через libusb, как Windows ASIO-драйвер. Он обходит изохронные
UAC2-транзакции (~8000 IRQ/с на устройстве) и не требует патча ядра или
VID/PID quirk. Текущий статус: **PCM S32_LE 2/4/6/8 каналов 44.1–768 кГц + native
DSD64–512 через DSD_U32_BE/LE** (без распаковки DoP). См. [alsa-plugin/README.md](alsa-plugin/README.md)
(русская версия [alsa-plugin/README.ru.md](alsa-plugin/README.ru.md)).

## Вариант 1 (без пересборки ядра): `quirk_alias`

`snd-usb-audio` предоставляет параметр `quirk_alias`, который подменяет USB ID
только для поиска quirk. Псевдоним на vendor `152a` (Thesycon,
`QUIRK_FLAG_DSD_RAW`) включает native DSD на непропатченном ядре.

### Универсальный установщик (рекомендуется)

`purecore-linux-setup.sh` — один самодостаточный POSIX-shell скрипт:
`install`, `uninstall` и `check` встроены; дополнительные файлы и загрузки не
нужны.

```bash
sudo sh linux/tools/purecore-linux-setup.sh install
# предпросмотр плана без изменений:
sudo sh linux/tools/purecore-linux-setup.sh install --dry-run
```

Что делает `install`:

- **`snd-usb-audio` собран как модуль** — устанавливает
  `/etc/modprobe.d/snd-usb-audio-purecore.conf` с
  `options snd-usb-audio quirk_alias=12092468:152a8852`, затем пытается
  перезагрузить модуль; если он занят, просит перезагрузить систему.
- **`snd-usb-audio` встроен в ядро** — `modprobe.d` не действует на встроенные
  драйверы. Скрипт определяет активный загрузчик (GRUB через
  `/etc/default/grub` + `update-grub`/`grub-mkconfig`/`grub2-mkconfig`,
  `grubby` в Fedora/RHEL, `kernelstub`, записи systemd-boot,
  `/boot/firmware/cmdline.txt` или `/boot/cmdline.txt` в Raspberry Pi),
  выводит предупреждение с точными файлами/командой, **запрашивает явное
  подтверждение `[y/N]`** и только после `y`/`yes` создаёт резервные копии в
  `/var/backups/purecore-linux-quirk/` и правит командную строку ядра.
- **Нет интерактивного терминала / ответ `N`** — загрузчик не трогается;
  скрипт печатает ручную инструкцию и выходит со статусом 3.
- **Загрузчик не распознан** — также без изменений; печатается ручная
  инструкция, скрипт выходит со статусом 3.

Правки загрузчика записываются в `/etc/purecore-linux-quirk.state`.
Обратная операция также выводит предупреждение и спрашивает подтверждение
(`--dry-run` изменений не вносит):

```bash
sudo sh linux/tools/purecore-linux-setup.sh uninstall
```

Если предпочитаете ручной вариант для модульной сборки:

```bash
sudo install -D -m 0644 linux/modprobe.d/snd-usb-audio-purecore.conf \
    /etc/modprobe.d/snd-usb-audio-purecore.conf
sudo modprobe -r snd-usb-audio && sudo modprobe snd-usb-audio
```

Содержимое файла:

```
options snd-usb-audio quirk_alias=12092468:152a8852
```

Для встроенного `snd-usb-audio` добавьте в командную строку загрузчика:

```
snd_usb_audio.quirk_alias=12092468:152a8852
```

Проверьте, что параметр действительно применён:

```bash
cat /sys/module/snd_usb_audio/parameters/quirk_alias
dmesg | grep -iE 'quirk alias|PureCore|1209|2468'
```

## Вариант 2 (рекомендуется для своих ядер / upstream): патч quirk

Патч добавляет строку в `quirk_flags_table` в `sound/usb/quirks.c`:

```c
DEVICE_FLG(0x1209, 0x2468, /* PureCore USB Hi-Resolution Audio */
           QUIRK_FLAG_DSD_RAW),
```

Файл: `linux/patch/0001-ALSA-usb-audio-add-PureCore-1209-2468-QUIRK_FLAG_DSD_RAW.patch`.

```bash
cd /path/to/linux
patch -p1 < /path/to/PureCore/linux/patch/0001-ALSA-usb-audio-add-PureCore-1209-2468-QUIRK_FLAG_DSD_RAW.patch
# пересобрать ядро/модуль snd-usb-audio и загрузить его
```

Патч основан на контексте Linux 6.1 (Rockchip 6.1 и близкие mainline 6.x).
На другой версии он применится со смещением при сдвиге строк; если контекст
изменился, просто вставьте две строки `DEVICE_FLG` в `quirk_flags_table` рядом с
другими записями `QUIRK_FLAG_DSD_RAW`.

## Проверка на Linux-хосте

```bash
lsusb -d 1209:2468 -v | sed -n '/AudioStreaming/,+8p'
cat /proc/asound/cards
grep -n -E 'dsd|DSD|Format:|Rates:|Altset|Endpoint' /proc/asound/card*/stream0
```

Ожидается: формат DSD появляется в `stream0`:

```
Format: DSD_U32_BE
```

(для RAW_DATA alt setting 2), а список `Rates:` содержит
88200/176400/352800/705600 и после обновления прошивки —
96000/192000/384000/768000.

Также выполните:

```bash
sh linux/tools/purecore-linux-setup.sh check
```

Проверьте через `aplay` (ALSA должна принять формат; замените `/dev/zero` на
реальный DSD-поток при необходимости):

```bash
aplay -l
aplay --dump-hw-params -D hw:0,0 -f DSD_U32_BE -r 88200 -c 2 /dev/zero
```

(Используйте номер карты из `aplay -l`. В Roon/HQPlayer выберите устройство
PureCore ALSA и включите native DSD, а не DoP, если плеер не переключает формат
автоматически.)

## Два PCM-устройства: 7.1 и стерео 768 (прошивка 2.4.0+)

Композитное UAC2-устройство — одна ALSA-карта с двумя PCM-устройствами
воспроизведения:

- `hw:N,0` / `USB Audio` — 8 каналов 7.1;
- `hw:N,1` / `USB Audio #1` — стерео 2 канала, 44.1–705.6/768 кГц.

8-канальный выход сам в стерео на высоких ставках не переключается; для
705.6/768 кГц выбирайте стерео-устройство (`aplay -D hw:N,1 file.wav`).

`purecore-linux-setup.sh install` ставит набор профилей `alsa-card-profile`
и udev-правило, чтобы PipeWire показывал оба выхода в обычном микшере
(`PureCore 7.1`, `PureCore Stereo 768` и общий `PureCore 7.1 + Stereo 768`),
плюс drop-in PipeWire с разрешёнными 705.6/768 кГц. После установки
перезапустите пользовательскую аудиосессию:

```bash
systemctl --user restart wireplumber pipewire pipewire-pulse
```

`uninstall` удаляет эти файлы хоста.

Эти профили относятся к PipeWire/PulseAudio (ALSA Card Profile), а не к самой
ALSA. На голой ALSA оба PCM-устройства уже видны напрямую в `aplay -l` как
`hw:N,0` (8ch) и `hw:N,1` (стерео); набор профилей, udev-правило и PipeWire
drop-in просто игнорируются (и не ставятся, если `alsa-card-profile` не
установлен). Native DSD на голой ALSA по-прежнему требует quirk
`snd-usb-audio`, который ставит тот же скрипт.

## Формат данных и совместимость

- UAC2 alt2 передаёт сырой DSD: стерео, 4 байта на канал на LRCK-фрейм,
  старший байт первым (MSB-first).
- Linux `DSD_U32_BE` формирует именно такой порядок байт в памяти, поэтому
  байтовый swap на Linux-хосте не нужен.
- Гаджет принимает сырой DSD в ALSA-карту захвата `u_audio`, а `uac2_router`
  выполняет существующее преобразование `BSWAP32` в `DSD_U32_LE` для I2S —
  этот проверенный тракт не изменён.
- PCM через alt1 не изменён; Linux видит PCM и DSD на одном устройстве (разные
  alt-настройки), переключение выполняет `snd-usb-audio`.

## Прошивка устройства

- **DSD64–512 (семейство 44.1, LRCK 88200/176400/352800/705600)** работает на
  текущей прошивке: alt2 уже преобразует LRCK в битрейт DSD.
- **DSD64–512 (семейство 48, LRCK 96000/192000/384000/768000)** требует патча
  `ext_tree/patches/linux_rv1106_dsd48_alt2.patch` (добавляет частоты 48k в
  преобразование alt2 в `u_audio.c`). Он уже добавлен в
  `BR2_LINUX_KERNEL_PATCH` в defconfig; пересоберите `./build_ubifs.sh` и
  прошейте `buildroot/output/images/boot.img`.
  Без этого патча 48k-DSD на alt2 не преобразуется в битрейт, и
  `uac2_router` воспринимает его как PCM.

## Почему не функция B / ASIO в Linux?

Функция B (vendor raw, bulk OUT) — наш обход отсутствия native DSD в Windows
WASAPI. В Linux стандартный путь ALSA UAC2 с alt2 поддерживает native DSD
нативно, поэтому плеерам не нужен ASIO-мост. Vendor-интерфейс остаётся
доступным для эксклюзивного использования Windows-стороной
(`PureCoreASIO.dll`). Если позже понадобится управление функцией B из Linux, это
будет отдельный userspace ALSA-плагин/демон; для стандартного воспроизведения
Linux он не нужен.

## Устранение неполадок

- Нет `DSD_U32_BE` в `stream0`: проверьте, что `quirk_alias` виден в
  `/sys/module/snd_usb_audio/parameters/quirk_alias`, что модуль перезагружен
  или система перезагружена, и что `snd-usb-audio` не встроен в ядро без
  параметра командной строки ядра. В `dmesg` должно быть
  `applying quirk alias 1209:2468 -> 152a:8852` (или
  `quirk_flags ... for device 1209:2468`).
- Устройство видно в `lsusb`, но карты нет в `/proc/asound/cards`: проверьте
  `dmesg | grep -i snd` и убедитесь, что UAC2 alt0/alt1/alt2 не занят другой
  функцией (одновременно активна только одна: UAC2 или vendor raw).
- 48k-DSD не появляется или играет как PCM: проверьте, что прошивка содержит
  `linux_rv1106_dsd48_alt2.patch` (`dmesg | grep -E 'DSD mode|DSD recheck'`;
  для 96000 должно печататься `96000 Hz → 3072000 Hz`), и проверьте `sysfs
  rate` на `uac_card1` во время потока.
- Если плеер поддерживает только DoP, включите в нём native DSD (ALSA
  `DSD_U32_BE`) — DoP этим устройством не требуется и не используется.
