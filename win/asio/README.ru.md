# asio

> English version: [README.md](README.md)

User-mode `PureCoreASIO.dll`: COM IASIO + транспорт WinUSB. Здесь же лежат заголовки ASIO SDK.

Драйвер предоставляет 8 выходных каналов. PCM поддерживает 2/4/6/8 чередующихся 32-битных канала (до 192 кГц при выборе более двух каналов); DSD64–512 остаётся стерео. Стерео PCM сохраняет полный диапазон 44.1–768 кГц. Для многоканального режима нужна прошивка с поддержкой vendor-запроса `SET_CHANNELS` (патч `linux_rv1106_multichannel.patch`).

## Лицензия

Код PureCore ASIO в этом каталоге (кроме `sdk/`) лицензирован по **GPL-3.0-or-later**.
Вендорный Steinberg ASIO SDK 2.3.5 (`sdk/`) используется по варианту **GPLv3** (см. `sdk/LICENSE.txt`).
См. корневой `LICENSE`, `THIRD_PARTY_LICENSES.ru.md` и `LICENSES/GPL-3.0-or-later.txt`.
