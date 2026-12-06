#!/bin/sh
# runupload.sh — nahraje kompletni Genesis emulator na (novy) PAX:
#   genesis.so -> slot PMI80.so, pozadi menu genesis.bmp, hry game1..3.md
# Spoustej z adresare AI:  ./runupload.sh [TTY]   (default ACM0)
# Kdyz chybi genesis.so, nejdriv ho prelozi (make).
set -e
cd "$(dirname "$0")"

TTY=${1:-ACM0}
DIR=/data/app/MAINAPP
SLOT=$DIR/lib/PMI80.so

push(){
    echo "  $1 -> $2"
    python3 ../client.py "$TTY" push "$1" "$2" >/dev/null
}

echo "=========================================="
echo "  PAX Genesis upload ($TTY)"
echo "=========================================="

if [ ! -f genesis.so ]; then
    echo "[0/3] genesis.so chybi, prekladam ..."
    make
fi

echo "[1/3] Emulator"
push genesis.so "$SLOT"

echo "[2/3] Pozadi menu"
push roms/genesis.bmp "$DIR/genesis.bmp"

echo "[3/3] Hry"
push "roms/Another World (Europe).md" "$DIR/game1.md"
push "roms/Micro Machines 2 - Turbo Tournament (Europe) (J-Cart) (Alt 1).md" "$DIR/game2.md"
push "roms/Prince of Persia 2 - The Shadow and the Flame (Europe) (Proto).md" "$DIR/game3.md"

echo "=== overeni na PAXu ==="
python3 ../client.py "$TTY" ls "$DIR/lib" | grep PMI80.so
python3 ../client.py "$TTY" ls "$DIR" | grep -E "game[123]\.md|genesis\.bmp"

echo "=========================================="
echo "  Hotovo. Na PAXu spust slot PMI80."
echo "=========================================="
