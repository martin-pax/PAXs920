#!/bin/sh
# build_arm.sh - emulC64.so (Frodo Lite) pro PAX. Jadro z ../frodo4/src; obj/ = ARM objekty.
#   ./build_arm.sh        prelozi jen nase soubory (frontend, Display, compat) + jadro, kdyz chybi
set -e
cd "$(dirname "$0")"
S=../frodo4/src
ACXX="arm-linux-gnueabi-g++ -std=c++20 -O2 -w -marm -march=armv6 -fPIC -fno-exceptions -fno-rtti -DPRECISE_CPU_CYCLES=1 -DPRECISE_CIA_CYCLES=1 -Isdl_shim -Icompat_inc -include format -I. -I$S"
mkdir -p obj
for f in CPUC64 VIC CIA VIA CPU1541 SID IEC Tape Cartridge REU SAM 1541fs 1541d64 1541t64 1541gcr Prefs C64; do
    [ -f obj/$f.o ] || $ACXX -c $S/$f.cpp -o obj/$f.o
done
$ACXX -c Display.cpp  -o obj/Display.o
$ACXX -c frontend.cpp -o obj/frontend.o
[ -f obj/zz_compat.o ] || arm-linux-gnueabi-gcc -O2 -marm -march=armv6 -fPIC -c compat.c -o obj/zz_compat.o
arm-linux-gnueabi-g++ -shared -nostartfiles -o c64frodo.so obj/*.o -static-libstdc++ -static-libgcc -lm
arm-linux-gnueabi-strip --strip-all -o emulC64.so c64frodo.so
ls -la emulC64.so
arm-linux-gnueabi-objdump -T emulC64.so | grep -o "GLIBC_[0-9.]*" | sort -uV | tr '\n' ' '; echo
