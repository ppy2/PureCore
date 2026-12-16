#!/bin/sh
# Build the PureCore Windows user-mode ASIO driver (x64 + x86) and installer.
set -eu

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

# 1. PureCoreASIO.dll, PureCoreASIO32.dll in win/build/
make -C "$HERE/win/asio" all

# 2. win/dist/PureCoreASIO-Setup-*.exe via Inno Setup under Wine
sh "$HERE/win/install/build_installer.sh"
