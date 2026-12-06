#!/bin/sh
# runupload.sh — nahraje ZX Spectrum emulator (unrealspeccyp) na PAX:
#   zx.so -> lib/zxemu.so (hodiny: stranka 1, klavesa 3 "ZX Spectrum"), hry games/* -> /data/app/MAINAPP/zx/
# Spoustej z adresare AI/zx:  ./runupload.sh [TTY] [all|so|games]   (default ACM0 all)
# Puvodni emulator je zalohovany v zxemu_STARY.so (vraceni: push zxemu_STARY.so na stejny slot).
# Dalsi hry: na SD kartu do slozky ZX/ (v emulatoru polozka [SD karta]).
set -e
cd "$(dirname "$0")"

TTY=${1:-ACM0}
WHAT=${2:-all}
APP=/data/app/MAINAPP
SLOT=$APP/lib/zxemu.so

push(){
    echo "  $1 -> $2"
    python3 ../../client.py "$TTY" push "$1" "$2" >/dev/null
}

[ -f zx.so ] || { echo "zx.so chybi, prekladam ..."; make; }

if [ "$WHAT" != "games" ]; then
    echo "[1/2] Emulator"
    push zx.so "$SLOT"
fi
if [ "$WHAT" != "so" ]; then
    echo "[2/2] Hry -> $APP/zx/ (slozku vytvori emulator pri prvnim spusteni)"
    for g in games/*; do push "$g" "$APP/zx/$(basename "$g")" || echo "  !! nepovedlo se - spust emulator jednou a pak: ./runupload.sh $TTY games"; done
fi

echo "=== overeni ==="
python3 ../../client.py "$TTY" ls "$APP/lib" | grep zxemu.so || true
python3 ../../client.py "$TTY" ls "$APP/zx" || true
echo "Hotovo. Na PAXu v hodinach: stranka 1, klavesa 3 (ZX Spectrum). Log: client.py $TTY pull $APP/zx.log"
