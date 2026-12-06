#!/bin/sh
# hosttest.sh - nativni (x86) test Frodo Lite portu. Boot na READY. -> hosttest.png
# Pouziti: ./hosttest.sh [pocet_snimku]   (default 150 = ~3 s)
set -e
cd "$(dirname "$0")"
N=${1:-150}
T=${HOSTTEST_DIR:-/tmp/frodo_hosttest}
S=../frodo4/src
mkdir -p "$T/obj"

CXX="g++ -std=c++20 -O2 -w -fno-exceptions -fno-rtti -DPRECISE_CPU_CYCLES=1 -DPRECISE_CIA_CYCLES=1 -Isdl_shim -Icompat_inc -include format -I. -I$S"

# jadro + nase soubory (ne SC, ne original Display/main)
CORE="CPUC64 VIC CIA VIA CPU1541 SID IEC Tape Cartridge REU SAM 1541fs 1541d64 1541t64 1541gcr Prefs C64"
for f in $CORE; do
    [ "$T/obj/$f.o" -nt "$S/$f.cpp" ] 2>/dev/null || $CXX -c "$S/$f.cpp" -o "$T/obj/$f.o" &
done
wait
$CXX -DFRODO_HOSTTEST=$N -D_init=frodo_test_init -DFB_PATH="\"$T/fb.raw\"" -c Display.cpp  -o "$T/obj/Display.o"
$CXX -DFRODO_HOSTTEST=$N -D_init=frodo_test_init -DFB_PATH="\"$T/fb.raw\"" -c frontend.cpp -o "$T/obj/frontend.o"
g++ -O2 -o "$T/frodotest" "$T"/obj/*.o -lm

( cd "$T" && ./frodotest 2>&1 | grep -E '^\[FRODO\]|^\[TEST\]|crashed|READY' || true )
python3 -c "from PIL import Image; Image.open('$T/hosttest.ppm').resize((640,480)).save('hosttest.png')"
echo "-> hosttest.png"
