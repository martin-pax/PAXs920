#!/bin/sh
# hosttest.sh — nativni (x86) test jadra + frontendu bez PAXu.
# Pouziti: ./hosttest.sh <obraz_C.img|-> <sekund> "<prikaz>"   -> vysledek hosttest.png
# Napr.:   ./hosttest.sh ~/ttgo_vga/hd20_DOSPROG.img 20 'cd games\rdigger\r'
set -e
cd "$(dirname "$0")"
T=${HOSTTEST_DIR:-/tmp/pc_hosttest}
IMG=${1:--}; SEC=${2:-12}; CMD=${3:-ver\\r}
mkdir -p $T/pc $T/obj
D=Faux86-remake/data
cp $D/pcxtbios.bin $T/pc/pc_bios.bin; cp $D/videorom.bin $T/pc/pc_video.bin
cp $D/asciivga.dat $T/pc/pc_ascii.dat; cp $D/rombasic.bin $T/pc/pc_basic.bin
[ -f $T/pc/pc_fd.img ] || cp ../../8086tiny/8086tiny-VHB2/freedos.img $T/pc/pc_fd.img
rm -f $T/pc/pc_hd.img $T/pc/pc.cfg; [ "$IMG" != "-" ] && cp "$IMG" $T/pc/pc_hd.img
truncate -s 153600 $T/fb.raw
F="-O2 -w $HOSTTEST_CFLAGS -DARDUINO -DPAX -fno-exceptions -fno-rtti -include pax_prelude.h -IFaux86-remake/src -Icompat -I.."
for f in Faux86-remake/src/*.cpp; do b=$(basename $f .cpp); [ $T/obj/$b.o -nt $f ] || g++ $F -c $f -o $T/obj/$b.o & done; wait
g++ $F -DPC_HOSTTEST=$SEC -DPC_HOSTTEST_CMD="\"$CMD\"" -DFB_PATH="\"$T/fb.raw\"" -DDIR_APP="\"$T/pc/\"" \
    -D_init=pc_init_test -c pc.cpp -o $T/obj/pc.o
g++ -o $T/pctest $T/obj/*.o -lm
(cd $T && ./pctest | grep -E "^\[PC\]|^\[TEST\]")
python3 -c "from PIL import Image; Image.open('$T/hosttest.ppm').resize((640,480)).save('hosttest.png')"
echo "-> hosttest.png"
