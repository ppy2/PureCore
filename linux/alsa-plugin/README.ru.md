# PureCore ALSA-плагин raw bulk (PCM + native DSD) для Linux

> English version: [README.md](README.md)

Пользовательский PCM-плагин ALSA, который воспроизводит напрямую через
**vendor bulk-интерфейс Function B** (интерфейс 2, класс `0xFF`) — тот же
протокол, что использует `win/asio/PureCoreASIO.dll`. Это Linux-аналог
ASIO-пути на Windows:

- не нужен драйвер ядра, VID/PID quirk и патч `snd-usb-audio` для DSD;
- bulk OUT вместо изохронного UAC2 с `bInterval=1`: гаджет RV1106
  обрабатывает сотни завершений bulk-запросов в секунду вместо ~8000
  микрофреймовых прерываний/с;
- закрытое управление темпом через `GET_STATUS` v2 (`frames_consumed` /
  `queued_frames`) каждые 20 мс, целевой запас очереди 5 мс (`time_fill_ms`);
- bit-perfect PCM `S32_LE`, 2/4/6/8 каналов, 44.1–768 кГц
  (многоканал — до 384 кГц);
- native DSD64–512 в семействах 44.1 и 48, стерео, через ALSA `DSD_U32_BE`
  (основной, совпадает с wire UAC2 raw) и `DSD_U32_LE` (байты меняются на
  те же wire-слова). Частоты LRCK: 88200/96000/176400/192000/352800/384000/
  705600/768000. Это та же модель native DSD, что в Windows ASIO
  (`ASIOSTDSDInt8LSB1` → MSB-first wire-байты): DoP не распаковывается,
  плеер должен отдавать native DSD. `SET_FORMAT fmt=1` выбирает индекс
  битрейта DSD.

## Сборка и установка

Зависимости: `libasound2-dev`, `libusb-1.0-0-dev`, `pkg-config`, компилятор C.

```bash
cd linux/alsa-plugin
make
sudo ./purecore-alsa-install.sh
```

Установщик копирует `libasound_module_pcm_purecore_raw.so` в каталог плагинов
ALSA, ставит udev-правило `60-purecore-raw.rules` (`1209:2468`,
`GROUP="audio"`, `TAG+="uaccess"`) и документацию. Ядро не меняется.

Добавьте описание PCM в `~/.asoundrc` или `/etc/asound.conf` (образец в
`purecore_raw.conf`):

```
pcm.purecore_raw {
    type purecore_raw
    time_fill_ms 5
    hint {
        show on
        description "PureCore Raw USB bulk (PCM 44.1-768 kHz)"
    }
}
```

## Использование

```bash
aplay -D purecore_raw -f S32_LE -r 44100 -c 2 file.wav
aplay -D purecore_raw -f S32_LE -r 768000 -c 2 file.wav
aplay -D purecore_raw -f S32_LE -r 384000 -c 8 file.wav
# native DSD (file.raw — interleaved stereo DSD_U32_BE, 4 байта/канал/LRCK)
aplay -D purecore_raw -f DSD_U32_BE -r 88200 -c 2 -t raw file.raw
aplay -D purecore_raw -f DSD_U32_BE -r 705600 -c 2 -t raw file.raw
```

MPD/squeezelite: выберите ALSA PCM-устройство `purecore_raw`. Плагин —
пользовательский PCM (не звуковая карта), поэтому плееры, перечисляющие
только ядерные ALSA-карты (некоторые настройки Roon), могут его не увидеть;
используйте плеер, принимающий имя ALSA PCM.

`snd-usb-audio` оставляйте загруженным: он владеет UAC2-интерфейсами
(UAC2-карты могут быть видны в микшере, но должны простаивать), а плагин
забирает только vendor-интерфейс 2 через libusb. `uac2_router` на устройстве
даёт vendor Raw приоритет и автоматически переключает I2S при выборе alt 1.

## Тесты (без железа)

Переменная `PURECORE_RAW_TRANSPORT=mock` включает имитацию транспорта
(виртуальные часы, backpressure, телеметрия `GET_STATUS`).
`PURECORE_RAW_MOCK_DUMP=/path/file.raw` сохраняет байты, которые плагин
отправил бы по bulk OUT; используется для проверки побитовой точности PCM и
корректности кольцевого буфера на обёртке.

```bash
PURECORE_RAW_TRANSPORT=mock aplay -D purecore_raw -f S32_LE -r 192000 -c 2 /dev/zero
```

## Про протокол

См. `docs/PROTOCOL.md`. Плагин повторяет транспорт из
`win/asio/win_device.cpp`:

- `SET_CHANNELS` (`0x14`) для 4/6/8-канального PCM, `SET_FORMAT` (`0x10`) с
  индексом формата/частоты, alt 1 для потока, alt 0 для простоя;
- пакеты bulk OUT до 4096 байт, выровненные по размеру кадра (4080 байт для
  6-канального 24-байтового кадра);
- цикл `GET_STATUS` каждые 20 мс и часы воспроизведения задают темп ALSA
  hw_ptr и держат capture-кольцо устройства около целевого заполнения.

## Ограничения

- Только воспроизведение; capture не реализован.
- Только native DSD (без распаковки DoP); DSD — только стерео.
- Один поток/устройство на процесс (libusb захватывает интерфейс 2);
  повторное открытие ждёт закрытия первым плеером.
- Нужны права на `/dev/bus/usb` (udev-правило).

## Поддерживаемые Linux-системы

Установщик собирает плагин нативно под текущую архитектуру:
**x86_64, aarch64/arm64, armv7l/armv6l (Raspberry Pi 32-bit), i686, riscv64,
ppc64le** и другие Linux-архитектуры с C-компилятором. Дистрибутив
определяется автоматически, пакеты зависимостей ставятся через его пакетный
менеджер:

| Семейство | Определяемые ID / примеры | Пакетный менеджер / пакеты |
|---|---|---|
| Debian | Debian, Ubuntu, Raspberry Pi OS, Armbian, Linux Mint, Pop!_OS, Kali, Devuan | `apt-get`: `build-essential pkg-config libasound2-dev libusb-1.0-0-dev` |
| Fedora/RHEL | Fedora, RHEL, CentOS, Rocky, AlmaLinux, Oracle Linux, Nobara | `dnf`/`yum`: `gcc make pkgconf-pkg-config alsa-lib-devel libusb1-devel` (fallback `pkgconfig`) |
| Arch | Arch, Manjaro, EndeavourOS, Garuda | `pacman`: `base-devel pkgconf alsa-lib libusb` |
| openSUSE | openSUSE Leap/Tumbleweed, SLES | `zypper`: `gcc make pkg-config alsa-devel libusb-1_0-devel` |
| Alpine | Alpine, postmarketOS | `apk`: `build-base pkgconf alsa-lib-dev libusb-dev` |
| Void Linux | Void | `xbps-install`: `base-devel pkgconf alsa-lib-devel libusb-devel` |
| Gentoo | Gentoo, Funtoo | `emerge` |
| Clear Linux | Clear Linux | бандлы `swupd` |
| Buildroot/Yocto/кастом | SBC без пакетного менеджера | использует готовый toolchain/заголовки, иначе печатает список пакетов |

Особенности ARM/SBC:
- **Raspberry Pi OS 32-bit (armhf) и 64-bit (arm64)**, **Armbian**,
  **Raspberry Pi OS Lite**, **Ubuntu Server ARM**, **Manjaro ARM**,
  **Fedora ARM**, **Arch Linux ARM**, **Alpine на ARM** покрываются одной
  нативной сборкой; каталог плагинов ALSA выбирается под архитектуру
  (`/usr/lib/arm-linux-gnueabihf/alsa-lib`,
  `/usr/lib/aarch64-linux-gnu/alsa-lib`, `/usr/lib/alsa-lib` и т.п.).
- На минимальных образах SBC поставьте `libasound2-dev`/`libusb-1.0-0-dev`
  аналоги (или запустите установщик — он поставит их сам).
- Изменения ядра, device-tree и `snd-usb-audio` quirk не требуются; нужны
  только userspace-библиотеки и udev-правило для `1209:2468`.
- В системах без udev (некоторые Buildroot/Alpine) дайте аудио-пользователю
  доступ к `/dev/bus/usb` вручную или запускайте плеер от root.
- NixOS не устанавливается автоматически (неизменяемый `/nix/store`);
  собирайте в FHS-окружении или пакетируйте через nixpkgs.

Опции установщика:
```bash
sudo ./purecore-alsa-install.sh              # зависимости + сборка + установка
./purecore-alsa-install.sh --check           # состояние окружения
sudo ./purecore-alsa-install.sh --no-deps    # только готовый toolchain
sudo ./purecore-alsa-install.sh --no-config  # не писать конфиг ALSA
sudo ./purecore-alsa-install.sh --dry-run    # показать план
sudo ./purecore-alsa-install.sh --uninstall  # удалить плагин/udev/конфиг
```

## Производительность: почему через мост (заглушку) быстрее

Воспроизведение через виртуальную карту `PureCoreBridge` (snd-aloop мост) —
**быстрее и легче, чем напрямую в kernel-UAC2-карту**, это не только
совместимость:

- прямой `hw:CARD=Audi,DEV=1` идёт через изохронный endpoint USB Audio Class 2
  с `bInterval=1`: одна USB-транзакция каждые 125 мкс, ~8000 прерываний/с на
  хосте и на RV1106, отсюда периодические всплески CPU;
- мост передаёт через vendor bulk (Function B): bulk-пакеты до 4096 байт,
  closed-loop `GET_STATUS` v2 каждые 20 мс, сотни транзакций/с, без
  изохронного feedback;
- итог: ниже нагрузка на хост и RV1106, ровнее график CPU, те же побитовые
  PCM и native DSD, но добавляется задержка на кольцо loopback и буферы
  плагина.

Мост (заглушка) — штатный путь качественного воспроизведения на Linux, если
его задержка приемлема; прямой kernel-UAC2 остаётся для совместимости и
приложений, которые не умеют выбрать мост.

## Аппаратное Loopback-устройство (snd-aloop)

Установщик также собирает `/usr/bin/purecore-loopback-bridge` и ставит
systemd-сервис `purecore-loopback.service` и `/etc/modules-load.d/purecore-loopback.conf`.
Загружается kernel-модуль `snd-aloop`, поэтому в микшере и плеерах появляется
обычная аппаратная карта с id **PureCoreBridge** (её видят HQPlayer, MPD,
PipeWire и др.; в HQP через LD_PRELOAD-алиас она называется **PureCore Bridge**).

Как работает:
- id карты — `PureCoreBridge` (`options snd-aloop id=PureCoreBridge`), чтобы её
  было видно в плеерах/микшерах; у карты два PCM-устройства Loopback и
  **оба** (`DEV=0` и `DEV=1`) поддержаны (каждая playback-сторона спарена с
  противоположной capture-стороной);
- приложение открывает `hw:CARD=PureCoreBridge,DEV=0` или `DEV=1`; мост
  читает парную capture-сторону, повторяет
  формат/частоту/каналы приложения и передаёт поток побитово в `purecore_raw`
  (vendor bulk-интерфейс, а не изохронный UAC2);
- поддерживается: PCM `S32_LE` (а `S16_LE`/`S24_LE` расширяются до `S32_LE`),
  2/4/6/8 каналов, 44.1–768 кГц; native DSD `DSD_U32_BE` и `DSD_U32_LE`,
  стерео, DSD64–512 (LRCK 88.2–705.6 / 96–768 кГц), без DoP;
- USB-устройство мост открывает только во время активного воспроизведения в
  Loopback, поэтому прямой `purecore_raw` продолжает работать, когда Loopback
  молчит.

Для HQPlayer: выберите устройство **PureCore Bridge** в списке ALSA Device
(оба пункта рабочие; `DEV=0` и `DEV=1` играют), или пропишите
`device="hw:CARD=PureCoreBridge,DEV=0"` в `~/.hqplayer/settings.xml`. HQP увидит
его как аппаратную карту с native DSD. Установщик ставит LD_PRELOAD-алиас имён
и override desktop-файла HQP, чтобы вместо kernel-имени `Loopback`
показывалось `PureCore` / `Bridge`.

Отключить loopback при установке: `--no-loopback`. `--uninstall` удаляет
бинарник моста, сервис и файл автозагрузки модуля.
