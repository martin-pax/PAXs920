#!/bin/sh
# rungenesis.sh — prelozi genesis.so (PicoDrive frontend) a nahraje na PAX.
# ROM nahraje jen pokud jeste na zarizeni neni (velky prenos po seriove lince).
# Spoustej z adresare AI:  ./rungenesis.sh
set -e
cd "$(dirname "$0")"

SLOT=/data/app/MAINAPP/lib/PMI80.so
ROM_LOCAL="roms/Another World (Europe).md"
ROM_REMOTE=/data/app/MAINAPP/game.md
TTY=ACM0

echo "=========================================="
echo "  PAX GENESIS (PicoDrive) build + push"
echo "=========================================="

echo "[1/3] make ..."
make

echo "[2/3] ROM -> $ROM_REMOTE (pokud chybi; 1 MB po seriove lince chvili trva) ..."
if python3 ../client.py "$TTY" ls /data/app/MAINAPP 2>/dev/null | grep -q "game.md"; then
    echo "      ROM uz na zarizeni je, preskakuji. (Smazat: rucne, nebo zmenit tento skript.)"
else
    python3 ../client.py "$TTY" push "$ROM_LOCAL" "$ROM_REMOTE"
    echo "      ROM nahrana."
fi

echo "[3/3] genesis.so -> $SLOT ..."
python3 ../client.py "$TTY" push genesis.so "$SLOT"

echo "=========================================="
echo "  Hotovo. Na PAXu spust slot PMI80."
echo "  Ovladani: 2/8/4/6=smery, 1=B 5=A 3=C, Enter/func=START, X=konec."
echo "  Diagnostika [GEN]/[FB]/[KBD] jde na stdout."
echo "=========================================="
