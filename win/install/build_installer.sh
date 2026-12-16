#!/bin/sh
# Build PureCoreASIO-Setup.exe with Inno Setup ISCC (Linux + Wine).
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../.." && pwd)
WINEPREFIX=${WINEPREFIX:-$HOME/.wine-purecore}
ISCC=${ISCC:-$WINEPREFIX/drive_c/InnoSetup6/ISCC.exe}
if [ ! -f "$ISCC" ]; then
  echo "ISCC.exe not found at $ISCC; install Inno Setup 6 under Wine or set ISCC=/path/to/ISCC.exe" >&2
  exit 1
fi
mkdir -p "$ROOT/win/dist"
cd "$HERE"
WINEPREFIX="$WINEPREFIX" WINEDEBUG=-all wine "$ISCC" /Q PureCoreASIO.iss
ls -lh "$ROOT/win/dist"/PureCoreASIO-Setup-*.exe
