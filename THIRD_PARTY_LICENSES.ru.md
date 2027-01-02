# Лицензии третьих сторон и уведомления о распространении

Собственный код и документация PureCore лицензированы по MIT (см. `LICENSE`),
кроме файлов/каталогов со своим уведомлением о лицензии. Перечисленные ниже
компоненты третьих сторон **не** являются MIT и сохраняют свои лицензии.

## Патчи ядра Linux и производные файлы ядра

- `ext_tree/patches/linux_rv1106*.patch`, `ext_tree/patches/uboot.patch`
- `linux/patch/0001-ALSA-usb-audio-add-PureCore-1209-2468-QUIRK_FLAG_DSD_RAW.patch`
- `sound/soc/rockchip/rockchip_i2s_tdm.c` — доработанный драйвер контроллера
  I2S/TDM, получаемый из `ext_tree/patches/linux_rv1106.patch` (и последующих
  патчей feedback/MCLK). Это производная от драйвера Rockchip под
  GPL-2.0-only; исходные копирайты и авторы Rockchip сохранены, файл содержит
  `SPDX-License-Identifier: GPL-2.0-only`.
- `drivers/usb/gadget/function/f_vendor.c` (SPDX: `GPL-2.0+`)
- Лицензия: **GPL-2.0** (ядро Linux и производный от Rockchip драйвер
  `rockchip_i2s_tdm.c` — GPL-2.0-only; `linux/patch/...quirks...` и
  `f_vendor.c` — GPL-2.0-or-later). Полный текст: `LICENSES/GPL-2.0.txt`.
- При распространении прошивок с ядром нужно предоставить соответствующие
  исходники ядра, эти патчи, конфигурацию ядра и уведомления/предложение
  исходников по GPL.

## Buildroot и компоненты прошивки

- `buildroot/` — это Buildroot, распространяется по **GPL-2.0-or-later** с
  исключениями из `buildroot/COPYING` (у части файлов другие лицензии).
  Корневая MIT-лицензия на него не распространяется.
- Прошивки содержат сторонние пакеты под их лицензиями, включая Linux
  (GPL-2.0-only), U-Boot (GPL-2.0-or-later), BusyBox (GPL-2.0-only),
  библиотеки ALSA (LGPL-2.1-or-later), Dropbear (MIT-подобная) и другие.
  См. COPYING каждого пакета и вывод `legal-info` Buildroot.
- Полный текст LGPL-2.1: `LICENSES/LGPL-2.1-or-later.txt`.
- Публикуя архив прошивки, приложите уведомления о лицензиях третьих сторон
  и предоставьте соответствующие исходники (или действительное письменное
  предложение) для GPL/LGPL-компонентов.

## Windows ASIO-драйвер и Steinberg ASIO SDK

- `win/asio/` (код PureCore без `win/asio/sdk/`) лицензирован по
  **GPL-3.0-or-later**. Полный текст: `LICENSES/GPL-3.0-or-later.txt`.
- `linux/alsa-plugin/` (ALSA-плагин raw bulk PCM, userspace-порт
  ASIO-транспорта) лицензирован по **GPL-3.0-or-later**. Он линкуется с
  системными `alsa-lib` (LGPL-2.1-or-later) и `libusb-1.0`
  (LGPL-2.1-or-later).
- `win/asio/sdk/` содержит Steinberg ASIO SDK. Его собственный
  `win/asio/sdk/LICENSE.txt` предлагает выбор: проприетарная Steinberg ASIO
  License или **GPLv3**. Проект использует вариант **GPLv3**; оригинальные
  файлы SDK и их копирайты не изменены.
- Готовые `win/build/PureCoreASIO*.dll` и установщик содержат код под GPLv3.
  При их распространении приложите `LICENSES/GPL-3.0-or-later.txt`, это
  уведомление и соответствующие исходники (или письменное предложение).
  Значок в трее/панели использует официальную графику Steinberg
  ASIO-compatible по Steinberg ASIO Usage Guidelines.
- **"ASIO is a trademark and software of Steinberg Media Technologies GmbH."**
  Соблюдайте Steinberg ASIO Usage Guidelines для названия и логотипа ASIO.

## MIT-компоненты PureCore

Собственный код PureCore (например `ext_tree/package/uac2_router/`,
`ext_tree/package/buffer_daemon/`, скрипты проекта и документация,
`win/common/purecore_abi.h`) распространяется по MIT, если в файле не указано иное.
