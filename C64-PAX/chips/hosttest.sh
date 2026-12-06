#!/bin/sh
# hosttest.sh — nativni (x86) test C64 jadra + frontendu bez PAXu.
# Pouziti: ./hosttest.sh [sekund] [cesta_k_prg]
#   bez prg  -> jen bootne na READY.  (test ROM + VIC + CPU + render)
#   s prg    -> nahraje a spusti hru
# Vysledek: hosttest.png  (320x240, bez rotace)
set -e
cd "$(dirname "$0")"
SEC=${1:-4}
PRG=${2:-}
T=${HOSTTEST_DIR:-/tmp/c64_hosttest}
mkdir -p "$T"

# jadro je cele hlavickove -> jedna prekladova jednotka.
# -D makra s cestou musi do C dojit jako retezcovy literal (vcetne uvozovek).
gcc -O2 -w -std=gnu11 -Ichips -Isystems -I.. \
    -D_init=c64_init_test \
    -DC64_HOSTTEST=$SEC \
    -DFB_PATH="\"$T/fb.raw\"" \
    -DDIR_APP="\"$PWD/roms/\"" \
    ${PRG:+-DC64_HOSTTEST_PRG="\"$PRG\""} \
    c64front.c -o "$T/c64test" -lm

( cd "$T" && ./c64test | grep -E "^\[C64\]|^\[ROM\]|^\[TEST\]|^\[FB\]|^\[KBD\]" || true )

python3 -c "from PIL import Image; Image.open('$T/hosttest.ppm').resize((640,480)).save('hosttest.png')"
echo "-> hosttest.png"
