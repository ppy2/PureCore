# asio

> Русская версия: [README.ru.md](README.ru.md)

User-mode PureCoreASIO.dll: COM IASIO + WinUSB transport. ASIO SDK headers also live here.

The driver exposes 8 output channels. PCM supports 2/4/6/8 interleaved 32-bit channels (up to 192 kHz when more than two channels are selected); DSD64–512 remains stereo. Stereo PCM keeps the full 44.1–768 kHz range. Multichannel requires firmware with vendor `SET_CHANNELS` support (patch `linux_rv1106_multichannel.patch`).

## License

The PureCore ASIO driver code in this directory (excluding `sdk/`) is licensed under **GPL-3.0-or-later**.
The vendored Steinberg ASIO SDK 2.3.5 (`sdk/`) is used under its **GPLv3 option** (see `sdk/LICENSE.txt`).
See the repository root `LICENSE`, `THIRD_PARTY_LICENSES.md`, and `LICENSES/GPL-3.0-or-later.txt`.
