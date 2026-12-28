# Архитектура PureCore 2.1

> English version: [ARCHITECTURE.md](ARCHITECTURE.md)

USB ID: `0x1209:0x2468` (pid.codes, PureCore). Композитное устройство
`USB\VID_1209&PID_2468`; дочерние функции получают `&MI_xx`. Старый VID/PID
`152A:8852` из проекта PureCore/XingCore в этом проекте не используется.

```
                 Windows 10/11 x64                         RV1106 (Linux 6.1)
 ┌───────────────────────────────────────────┐       ┌──────────────────────────┐
 │ Roon / HQP / ASIO host                    │       │ configfs composite gadget │
 │  ├─ WASAPI → usbaudio2.sys (in-box)       │ USB   │  ├─ Function A: UAC2 PCM  │
 │  └─ ASIO   → PureCoreASIO.dll (user mode) │======>│  └─ Function B: vendor raw│
 │                  │ WinUSB (in-box)         │  HS   │        (f_vendor/u_audio) │
 └──────────────────┼────────────────────────┘       └──────────┬───────────────┘
                    │ MS OS 1.0: WinUSB GUID                    │ arbitration
                    ▼                                           ▼
             vendor interface B                     existing I2S / DSD path
                                                        (uac2_router → FPGA/DSC2)
```

## Оборудование

PureCore работает на обоих вариантах RV1106, на которых построены LuckFox Pico
Pro и Pico Max:

- **RV1106G2** (LuckFox Pico Pro) — 128 МБ DDR3L;
- **RV1106G3** (LuckFox Pico Max) — 256 МБ DDR3L.

Платы имеют одинаковый форм-фактор, распиновку и 256 МБ SPI NAND, поэтому один
образ прошивки подходит обеим. В DTS используется `compatible = "rockchip,rv1106"`
без фиксированного memory node: размер RAM передаёт U-Boot, а единственный
DDR-инициализирующий бинарник (`rv1106_ddr_924MHz_v1.15.bin`) покрывает обе
ёмкости. С полной UBIFS-сборкой `MemTotal` = 229 588 кБ на Pico Max (из 256 МБ;
в простое занято около 12 МБ) и 99 636 кБ на Pico Pro (из 128 МБ). Во время
воспроизведения DSD512 на Pico Pro (`DSD_U32_LE` 705600 на card0, карта захвата
Raw RUNNING) занято около 19 МБ, `MemAvailable` ~78 МБ, XRUN нет. Аппаратная
проверка: воспроизведение DSD512 подтверждено на обеих платах — Pico Max (G3)
и Pico Pro (G2).

Полная сборка резервирует 24 МБ под Rockchip DMA-BUF heap
(`rk_dma_heap_cma=24M` — камера/ISP/дисплей/NPU/RGA, ничего из этого PureCore
не использует); резерв можно убрать, освободив эту память, а ядро варианта
Extremely Minimal его не резервирует.

## Компоненты

- **Функция A (UAC2)**: существующий `f_uac2` + патчи DSD из проекта PureCore,
  сохраняющие PCM-частоты 44.1–768 кГц. Обслуживается штатным `usbaudio2.sys`
  (WASAPI), без нашего драйвера (штатный драйвер Windows).
- **Функция B (vendor raw)**: интерфейс класса 0xFF, alt0 idle / alt1
  streaming; bulk OUT (аудио) + bulk IN (статус). Реализована функцией
  гаджета ядра `f_vendor.c` (патч `linux_rv1106_composite.patch`); использует
  `u_audio` для виртуальной ALSA-карты захвата (`PureCoreRaw_Gadget`, sysfs
  `uac_cardN`). Управление — vendor control-запросами (см. `PROTOCOL.md`).
- **WinUSB**: интерфейс B объявляет дескрипторы Microsoft OS 1.0 (compatible
  ID `WINUSB`, расширенное свойство `DeviceInterfaceGUID =
  {4C1E9A72-6B3D-4F58-A2E7-9D0C5B8F1A36}`); Windows загружает штатный
  `winusb.sys` без нашего INF. Дескрипторы привязаны только к интерфейсу B
  (`f->os_desc_table`); UAC2 остаётся на `usbaudio2.sys`.
- **PureCoreASIO.dll**: user-mode ASIO COM DLL (x64/x86), транспорт WinUSB:
  поиск устройства по `DeviceInterfaceGUID`, `SET_FORMAT` → alt1 → bulk OUT.
  PCM `ASIOSTInt32LSB` 44.1–768 кГц и native DSD `ASIOSTDSDInt8LSB1`
  DSD64–512 (семейства 44.1/48). Код ядра и подпись не требуются. Пейсинг
  замкнутый через GET_STATUS: vendor-функция сообщает
  `frames_consumed`/`queued_frames` кольца захвата ALSA, а DLL оценивает
  скорость потребления и корректирует таймер (цель ~5 мс, ≥2 ASIO-блока).
- **Автоматическая маршрутизация**: `uac2_router` слушает uevent-события
  `u_audio` (`uac_cardN`, `STREAM_STATE=ON/OFF`) и переключает I2S на
  активную функцию. Приоритет у vendor raw (ASIO) перед UAC2/WASAPI: пока
  активен Raw-поток, короткая UAC2-сессия системного звука игнорируется и не
  прерывает ASIO; UAC2 выбирается только когда Raw-потока нет (или после его
  остановки). Когда активная карта переходит в OFF, а другая карта ещё
  передаёт поток, роутер возвращается к ней по приоритету (Raw первым); иначе
  останавливает I2S. Для vendor raw карты sysfs `rate` хранит raw-битрейт
  (битрейт DSD), который роутер использует для выбора `DSD_U32_LE` /
  LRCK = битрейт/32.

## Тактирование (v2.1)

Устройство поддерживает два взаимоисключающих источника MCLK в одном
унифицированном DTB:

- **Внутренний PLL** (по умолчанию, джампер разомкнут): GPLL RV1106 формирует
  45.1584 или 49.152 МГц при MCLK=1024x для семейств 44.1 и 48 кГц.
- **Внешние генераторы** (джампер GPIO4_C0 замкнут на GND): фиксированные
  45.1584 и 49.152 МГц, выбираемые GPIO1_D1; драйвер I2S использует внешние
  родительские клоки и не выполняет калибровку PLL.

GPIO4_C0 — пин 31 на LuckFox Pico Pro/Max (домен 1.8 В; GPIO4_C1 / пин 32 —
запасной, GND — пин 33). Джампер читается один раз драйвером
`rockchip_i2s_tdm` при probe; `/sys/devices/platform/ffae0000.i2s/mclk_source`
сообщает `pll` или `external`, а `S94ioi2s` соответственно устанавливает
регистр маршрутизации SoC. Внешний клок поступает на пин I2S MCLK (GPIO2_A2,
пин 26), а GPIO1_D1 (пин 20) выбирает частотный домен 44.1/48. Полная таблица
пинов LuckFox Pico Pro/Max и инструкция по подключению — в
[`EXTERNAL-MCLK.ru.md`](EXTERNAL-MCLK.ru.md).

## Ограничения

- Один UDC RV1106 → одно композитное USB-устройство, а не два физических
  устройства.
- Одновременное воспроизведение WASAPI и ASIO невозможно; переключение
  выполняется остановкой активного потока.
- WinUSB isoch в Windows 10 имеет ограничения с переменным размером
  изохронных пакетов; базовый вариант — bulk с буферизацией и управлением
  потоком по статусу.
- Функция A и функция B используют разные наборы эндпоинтов; проверять бюджет
  эндпоинтов DWC3 на этапе 1.
