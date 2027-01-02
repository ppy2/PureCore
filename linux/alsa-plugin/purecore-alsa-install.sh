#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Install the PureCore raw bulk ALSA plugin (host side, no kernel changes).
set -eu

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
PREFIX=${PREFIX:-/usr}
PKG_CONFIG=${PKG_CONFIG:-pkg-config}

if ! command -v "$PKG_CONFIG" >/dev/null 2>&1; then
    echo "pkg-config is required" >&2
    exit 1
fi
if ! "$PKG_CONFIG" --exists alsa libusb-1.0; then
    echo "required development packages: libasound2-dev libusb-1.0-0-dev" >&2
    exit 1
fi

make -C "$HERE"
ALSA_LIBDIR=$("$PKG_CONFIG" --variable=libdir alsa)
PLUGIN_DIR="$ALSA_LIBDIR/alsa-lib"
install -d "$PREFIX/lib/udev/rules.d" "$PREFIX/share/doc/purecore-alsa"
install -m 0644 "$HERE/libasound_module_pcm_purecore_raw.so" "$PLUGIN_DIR/"
install -m 0644 "$HERE/60-purecore-raw.rules" "$PREFIX/lib/udev/rules.d/60-purecore-raw.rules"
install -m 0644 "$HERE/purecore_raw.conf" "$HERE/example.asoundrc" \
    "$HERE/README.md" "$HERE/README.ru.md" "$PREFIX/share/doc/purecore-alsa/"
udevadm control --reload-rules 2>/dev/null || true
udevadm trigger --subsystem-match=usb --attr-match=idVendor=1209 2>/dev/null || true
echo "Installed $PLUGIN_DIR/libasound_module_pcm_purecore_raw.so"
echo "Add the pcm.purecore_raw block from purecore_raw.conf to ~/.asoundrc"
echo "or /etc/asound.conf, then test: aplay -D purecore_raw -f S32_LE -r 44100 -c 2 file.wav"
