# Vendor raw-протокол функции B (реализованная база)

> English version: [PROTOCOL.md](PROTOCOL.md)

Интерфейс: vendor-specific (класс 0xFF), **отдельный от UAC2** в той же
конфигурации. Реализован функцией гаджета ядра `f_vendor.c`
(`functions/vendor.usb0`, ALSA-карта `PureCoreRaw_Gadget` / `uac_cardN`).

## Альтернативные настройки (alt)

| alt | Назначение | Эндпоинты |
|---|---|---|
| 0 | idle (по умолчанию) | нет |
| 1 | потоковая передача | Bulk OUT (аудио), Bulk IN (статус) |

Поток включается стандартным `SET_INTERFACE(interface, alt=1)` и выключается
при `alt=0`. При включении `u_audio` поднимает виртуальную ALSA-карту захвата и
отправляет uevent `STREAM_STATE=ON` на `uac_cardN`; `uac2_router` автоматически
переключает I2S на этот источник (так же, как для UAC2).

## Control-запросы (bRequestType = 0x41 OUT / 0xC1 IN, wIndex = интерфейс B)

| bRequest | Имя | wValue | Данные | Назначение |
|---|---|---|---|---|
| 0x10 | SET_FORMAT | `(fmt << 8) \| idx` | нет | выбрать формат/частоту; `fmt=0` PCM, `fmt=1` DSD |
| 0x11 | START | — | нет | подтверждение (поток управляется alt-настройкой) |
| 0x12 | STOP | — | нет | подтверждение |
| 0x13 | GET_STATUS | — | IN 32 байта | статус (magic `PURE`, версия, состояние, частота, формат) |
| 0x14 | SET_CHANNELS | `2`, `4`, `6` или `8` | нет | число каналов PCM для следующего SET_FORMAT (только alt 0; по умолчанию 2) |

Таблицы `idx`:
- PCM (`fmt=0`): `0=44100, 1=48000, 2=88200, 3=96000, 4=176400, 5=192000,
  6=352800, 7=384000, 8=705600, 9=768000`;
- DSD (`fmt=1`): `0=2822400, 1=5644800, 2=11289600, 3=22579200,
  4=3072000, 5=6144000, 6=12288000, 7=24576000`.

Для DSD sysfs `rate` сообщает битрейт (как в UAC2 DSD), а ALSA-устройство
захвата открывается на LRCK = битрейт/32; `uac2_router` выполняет BSWAP32 и
открывает I2S в `DSD_U32_LE`. Важно: `u_audio_start_capture()` не должен
перезаписывать sysfs `rate` значением LRCK — vendor raw функция использует
`raw_format_locked` (патч `linux_rv1106_raw_dsd_rate.patch`), иначе роутер
воспринимает DSD как PCM.

`SET_CHANNELS` задаёт число каналов PCM для следующего `SET_FORMAT` и
сбрасывается в 2 после этого запроса формата (и при выборе alt 0).
Многоканальный PCM (4/6/8 каналов) принимается до 192 кГц; более высокие
PCM-частоты — только стерео. DSD всегда стерео (8 байт на фрейм LRCK),
независимо от предыдущего выбора каналов PCM.

## Аудиопоток (Bulk OUT)

- PCM: 2/4/6/8 чередующихся каналов, знаковый 32-битный little-endian;
  `4 * channels` байт/фрейм. PCM 4/6/8 каналов ограничен 192 кГц.
- DSD: стерео, 4 байта MSB-first на канал (8 байт/фрейм LRCK), как в UAC2
  alt 2 (BSWAP32 на стороне роутера).
- Устройство принимает bulk-запросы по 4096 байт (16 в полёте); данные
  попадают в виртуальную ALSA-карту захвата; при заполнении её буфера возникает
  естественное обратное давление (bulk-передача на хосте ждёт).

## Статус (32 байта, little-endian)

```
u32 magic;          // 0x50555245 'PURE'
u16 version;        // 2 (GET_STATUS v2 с телеметрией очереди)
u16 state;          // 0=idle, 1=streaming
u32 sample_rate;    // PCM Гц или DSD бит/с
u32 format;         // 0=PCM, 1=DSD
u32 frames_consumed;
u32 underruns;
u32 overruns;
u32 reserved;
```

GET_STATUS (версия 2) через EP0 control IN (32 байта):
- бит0 `state` = alt1 streaming, бит1 = запущен ALSA substream захвата;
- `frames_consumed` = `appl_ptr` ALSA-карты захвата (число LRCK-фреймов,
  прочитанных `uac2_router`, 32-битный счётчик с переполнением);
- `queued_frames` (последнее поле, бывшее reserved) = заполнение кольца
  захвата в LRCK-фреймах (`hw_ptr - appl_ptr` по модулю buffer_size).

`PureCoreASIO.dll` опрашивает GET_STATUS в отдельном потоке каждые 20 мс,
оценивает фактическую скорость потребления по приращению `frames_consumed` и
применяет фазовые/частотные коррекции к пейсингу (целевое заполнение ~5 мс,
минимум 2 ASIO-блока). Это закрывает дрейф клоков ПК/I2S без изменения
PCM/DSD-битпотока.

## Цель UAC2 feedback (sysfs)

Для UAC2/adaptive playback PI feedback в ядре по-прежнему автоматически
подстраивает `pitch` под USB-часы каждого хоста. Цель заполнения
capture-буфера задаёт роутер через `/sys/class/u_audio/uac_cardN/fb_target`
(фреймы; `0` — fallback `buffer_size / 4`). `uac2_router` каждые 100 мс читает
playback `snd_pcm_delay()` и поднимает `fb_target`, если I2S playback-кольцо
заполнено ниже 50%, и опускает до `2 * capture_batch_frames`, если выше
87.5%. Это замыкает контур по фактическому playback-кольцу и держит setpoint
выше естественного заполнения capture-буфера; аудио-битпоток не изменяется.
Vendor Raw/ASIO `fb_target` не использует (там работает телеметрия
GET_STATUS, описанная ниже).

## WinUSB (Windows)

Для интерфейса B включены дескрипторы Microsoft OS 1.0:
- compatible ID: `WINUSB`, sub-compatible ID пустой;
- расширенное свойство `DeviceInterfaceGUID` =
  `{4C1E9A72-6B3D-4F58-A2E7-9D0C5B8F1A36}` (REG_SZ);
- configfs гаджета: `os_desc/use=1`, `b_vendor_code=0xcd`, `qw_sign=MSFT100`,
  конфигурация `c.1` привязана к `os_desc/c.1`.

Windows автоматически привязывает `winusb.sys` только к интерфейсу B (MI_02)
без INF и test signing; UAC2 остаётся на `usbaudio2.sys`. Проверено в Windows
10: `DeviceInterfaceGUID` хранится в `Device Parameters`, а интерфейс
зарегистрирован в `Control\DeviceClasses\{4C1E9A72-...}`.

Windows запрашивает расширенные свойства с `bmRequestType=0xC1` и
`wValue=0x0002` (номер интерфейса в младшем байте); патч
`linux_rv1106_os_desc_fix.patch` дополнительно принимает вариант спецификации
`0xC0`/старший байт интерфейса. После изменения OS-дескриптора удалите
`HKLM\SYSTEM\CurrentControlSet\Control\UsbFlags\120924680312`, иначе Windows
не перечитает OS-дескриптор.

## Реализовано

- `PureCoreASIO.dll` (x64/x86): открытие WinUSB по DeviceInterfaceGUID,
  `SET_FORMAT`, `SET_INTERFACE alt1`, bulk OUT блоками по 4096 байт,
  остановка через alt0; PCM 44.1–768 кГц и DSD64–512 проверены с
  `asio_test.exe` и Roon (I2S `DSD_U32_LE`, DSD-on GPIO активен).
- `DeviceInterfaceGUID` регистрируется автоматически; регистрация ASIO:
  `win/install/install.bat` (HKLM\SOFTWARE\ASIO\PureCore ASIO + COM).

## Открытые вопросы (следующие этапы)

- Отдельный bulk IN эндпоинт статуса пока зарезервирован дескриптором и не
  используется.
- Убрать/заменить отладочные сообщения ядра перед релизом.
