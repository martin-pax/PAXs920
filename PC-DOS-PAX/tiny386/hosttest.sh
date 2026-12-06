#!/bin/sh
# hosttest.sh — nativni (x86) test tiny386 + PAX frontendu bez PAXu.
# Pouziti: ./hosttest.sh <obraz_C.img|-> <sekund> "<prikaz>" [kdy_psat_s] [obraz_A.img]  -> hosttest.png
# Napr.:   ./hosttest.sh ~/ttgo_vga/hd8_MSDOS622.img 20 'ver\r'
set -e
cd "$(dirname "$0")"
T=${HOSTTEST_DIR:-/tmp/pc386_hosttest}
IMG=${1:--}; SEC=${2:-12}; CMD=${3:-ver\\r}; AT=${4:-8}; FDA=${5:-}
mkdir -p $T/pc $T/obj
cp release/tiny386/bios.bin release/tiny386/vgabios.bin $T/pc/
rm -f $T/pc/*.img $T/pc/pc386.cfg
[ "$IMG" != "-" ] && cp "$IMG" $T/pc/win31.img
[ -n "$FDA" ] && cp "$FDA" $T/pc/a.img
truncate -s 153600 $T/fb.raw
F="-O2 -w -std=gnu99 $HOSTTEST_CFLAGS -DPAX -DBPP=16 -DUSE_FMOPL -Itiny386 -I.."
for s in i386 pc vga vgafont ide i8042 i8254 i8257 i8259 misc pci pcspk adlib fmopl sb16 ne2000 ini fpu; do
    [ $T/obj/$s.o -nt tiny386/$s.c ] || gcc $F -c tiny386/$s.c -o $T/obj/$s.o &
done; wait
gcc $F -DPC_HOSTTEST=$SEC -DPC_HOSTTEST_TYPE_AT=$AT -DPC_HOSTTEST_CMD="\"$CMD\"" -DFB_PATH="\"$T/fb.raw\"" \
    -DDIR_APP="\"$T/pc/\"" -D_init=pc_init_test -c pc386.c -o $T/obj/pc386.o
gcc -o $T/pctest $T/obj/*.o -lm
(cd $T && ./pctest | grep -E "^\[PC\]|^\[TEST\]|^\[PERF\]|^\[ROM\]")
python3 -c "from PIL import Image; Image.open('$T/hosttest.ppm').resize((640,480)).save('hosttest.png')"
echo "-> hosttest.png"
