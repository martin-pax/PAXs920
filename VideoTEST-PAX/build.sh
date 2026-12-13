#!/bin/sh
# Paths follow the author's source tree (AI/videotest next to pax_mp3radio/libmad, textCZ, AIRradarHTTPS/mbedtls).
# SBC decoder (Peter Barrett) is taken from upstream ESPflix, not vendored here:
[ -f sbc_decoder.c ] || { curl -fsSL -o sbc_decoder.c https://raw.githubusercontent.com/rossumur/espflix/master/src/sbc_decoder.cpp &&
  curl -fsSL -o sbc_decoder.h https://raw.githubusercontent.com/rossumur/espflix/master/src/sbc_decoder.h &&
  sed -i 's|#define sbc_decoder_h|#define sbc_decoder_h\n#include <stdint.h>|' sbc_decoder.h; } || exit 1
# VideoTEST -> videotest.so (hodiny: stranka 4, klavesa 8 = lib/so/videotest.so)
# HTTPS: ../../textCZ/https_get.c + puff.c + mbedTLS 4 (stejne jako radar)
# ./build.sh [push [ACM0]]   push = nahraje .so (videa a cfg se nahravaji zvlast, viz README)
M=../../AIRradarHTTPS/mbed/pax-terminal/external/mbedtls
L=../../pax_mp3radio/libmad
MAD="$L/bit.c $L/decoder.c $L/fixed.c $L/frame.c $L/huffman.c $L/layer12.c $L/layer3.c $L/stream.c $L/synth.c $L/timer.c $L/version.c $L/imdct_l_arm.S"
arm-none-eabi-gcc -shared -fPIC -O2 -fsigned-char -std=gnu99 -w -I /usr/arm-linux-gnueabi/include/ \
    -marm -mcpu=arm1136j-s -DFPM_ARM -DOPT_SPEED -DASO_IMDCT -I $L \
    -I $M/include -I $M/tf-psa-crypto/include -I $M/tf-psa-crypto/drivers/builtin/include \
    -o videotest.so videotest.c vt_audio.c sbc_decoder.c $MAD ../../textCZ/https_get.c ../../textCZ/puff.c ../../AIRradarHTTPS/mbed/pax-terminal/wifiupdate/mbedtls_entropy.c \
    $M/build/library/libmbedtls.a $M/build/library/libmbedx509.a $M/build/library/libmbedcrypto.a -nostartfiles -static -lm || exit 1
ls -l videotest.so
# stara glibc v PAXu nema stat/fstat/lstat (jen inline obaly __xstat) -> za behu "symbol lookup error" (exit 127)
BAD=$(arm-none-eabi-nm -D videotest.so | awk '$1=="U"{print $2}' | grep -xE 'stat|fstat|lstat|stat64|fstat64|lstat64|fstatat')
if [ -n "$BAD" ]; then echo "CHYBA: .so importuje $BAD - v PAXu neexistuje, pouzij fopen/fseek/ftell"; exit 1; fi
if [ "$1" = "push" ]; then python3 ../../client.py ${2:-ACM0} push videotest.so /data/app/MAINAPP/lib/so/videotest.so; fi
