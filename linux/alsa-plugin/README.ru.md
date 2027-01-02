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
