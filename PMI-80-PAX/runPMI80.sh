#!/bin/sh
# PMI-80 emulator (nova rychla verze pmi80.c: dotyk + skiny) -> slot lib/PMI80.so
# ./runPMI80.sh [push] [port]
arm-none-eabi-gcc -shared -fPIC -O2 -fsigned-char -fno-strict-aliasing -I /usr/arm-linux-gnueabi/include/ -o ePMI80.so pmi80.c -nostartfiles -static -lm || exit 1
ls -l ePMI80.so
arm-none-eabi-nm -D ePMI80.so | awk '$1=="U"{print $2}' | grep -E -x "stat|lstat|fstat|__xstat" && echo "!!! stat import - na PAXu neni"
if [ "$1" = "push" ]; then python3 ../client.py ${2:-ACM0} push ePMI80.so /data/app/MAINAPP/lib/PMI80.so; fi
