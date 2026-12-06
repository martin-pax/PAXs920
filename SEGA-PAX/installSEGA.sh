#!/bin/sh
# installSEGA.sh — nahraje SEGA Genesis emulator na PAX S920.
#
# Spousti se z menu hodin: 3. stranka, polozka (8) "SEGA Genesis".
# Hodiny ocekavaji emulator ve slotu /data/app/MAINAPP/lib/genesis.so,
# pozadi a hry primo v /data/app/MAINAPP/.
#
# Pouziti:  ./installSEGA.sh [TTY]      (default ACM0)
#
# Hotovy release (vsechno potrebne) je v tomto adresari:
#   genesis.so   - emulator (PicoDrive frontend, vstup _init)
#   genesis.bmp  - pozadi vyberoveho menu her
#   game1.md     - Another World (Europe)
#   game2.md     - Micro Machines 2 - Turbo Tournament (Europe) (J-Cart)
#   game3.md     - Prince of Persia 2 - The Shadow and the Flame (Proto)
#   game4.md     - Prince of Persia (Europe)
#   game5.md     - Flashback - The Quest for Identity (USA)
#
# Emulator si sam najde game1.md .. game6.md, nazev hry cte z hlavicky ROM.
# Novou hru staci pridat jako dalsi gameN.md do tohoto adresare.
#
# Vyvoj / dalsi pokusy zustavaji v ../AI (zdrojaky, Makefile, picodrive...).
set -e
cd "$(dirname "$0")"

TTY=${1:-ACM0}
DIR=/data/app/MAINAPP
CLIENT=../client.py

push(){
    echo "  $1 -> $2"
    python3 "$CLIENT" "$TTY" push "$1" "$2" >/dev/null
}

echo "=========================================="
echo "  PAX SEGA Genesis upload ($TTY)"
echo "=========================================="

echo "[1/3] Emulator -> slot genesis.so"
push genesis.so "$DIR/lib/genesis.so"

echo "[2/3] Pozadi vyberu her"
push genesis.bmp "$DIR/genesis.bmp"

echo "[3/3] Hry"
for g in game[1-6].md; do
    if [ -f "$g" ]; then push "$g" "$DIR/$g"; fi
done

echo "=== overeni na PAXu ==="
python3 "$CLIENT" "$TTY" ls "$DIR/lib" | grep genesis.so || true
python3 "$CLIENT" "$TTY" ls "$DIR"     | grep -E "game[1-6]\.md|genesis\.bmp" || true

echo "=========================================="
echo "  Hotovo. V hodinach: F na 3. stranku, pak (8) SEGA Genesis."
echo "=========================================="
