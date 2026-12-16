#!/bin/sh
# Build the PureCore Windows user-mode ASIO driver (x64 + x86) and installer.
set -eu

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
WINEPREFIX=${WINEPREFIX:-$HOME/.wine-purecore}
ISCC=${ISCC:-$WINEPREFIX/drive_c/InnoSetup6/ISCC.exe}

need_cmd() {
    command -v "$1" >/dev/null 2>&1 || {
        echo "ERROR: '$1' not found. Install MinGW-w64, Wine and make (Debian/Ubuntu: sudo apt install mingw-w64 wine make)." >&2
        echo "The ASIO SDK headers are already included in win/asio/sdk/." >&2
        exit 1
    }
}

need_cmd make
need_cmd x86_64-w64-mingw32-g++-posix
need_cmd i686-w64-mingw32-g++-posix
need_cmd wine

if [ ! -x "$ISCC" ]; then
    echo "ERROR: Inno Setup 6 compiler not found at $ISCC" >&2
    echo "Install Inno Setup 6 under Wine or set ISCC=/path/to/ISCC.exe (see docs/BUILD.md)." >&2
    exit 1
fi

# 1. PureCoreASIO.dll, PureCoreASIO32.dll in win/build/
make -C "$HERE/win/asio" all

# 2. win/dist/PureCoreASIO-Setup-*.exe via Inno Setup under Wine
sh "$HERE/win/install/build_installer.sh"
