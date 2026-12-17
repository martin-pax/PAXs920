#!/bin/sh
# build_linux.sh - fetch the original sources, add the SDL frontend, build ./csretro
# Works on Ubuntu/Debian and on WSL2 (Windows 10 21H2+ / Windows 11 with WSLg).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
if ! dpkg -s libsdl2-dev zlib1g-dev >/dev/null 2>&1; then
    echo "Installing build dependencies (sudo)..."
    sudo apt-get update && sudo apt-get install -y build-essential pkg-config libsdl2-dev zlib1g-dev git
fi
SRC="$HERE/CSRetro-PAX"
if [ ! -f "$SRC/machine.h" ]; then
    echo "Fetching CSRetro-PAX sources..."
    TMP=$(mktemp -d)
    git clone --depth 1 --filter=blob:none --sparse https://github.com/martin-pax/PAXs920.git "$TMP/repo"
    (cd "$TMP/repo" && git sparse-checkout set CSRetro-PAX)
    cp -r "$TMP/repo/CSRetro-PAX" "$SRC"; rm -rf "$TMP"
fi
cp "$HERE/cr_sdl.c" "$HERE/cr_font.h" "$HERE/Makefile.sdl" "$SRC/"
(cd "$SRC" && patch -p1 -N -s < "$HERE/native-resolution.patch") || true
make -C "$SRC" -f Makefile.sdl -j"$(nproc)"
cp "$SRC/csretro" "$HERE/csretro"
echo "Done: $HERE/csretro   (run ./csretro, or ./csretro pmd85 :demo)"
