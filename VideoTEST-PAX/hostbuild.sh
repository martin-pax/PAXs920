#!/bin/sh
# Paths follow the author's source tree (AI/videotest next to pax_mp3radio/libmad, textCZ, AIRradarHTTPS/mbedtls).
# SBC decoder (Peter Barrett) is taken from upstream ESPflix, not vendored here:
[ -f sbc_decoder.c ] || { curl -fsSL -o sbc_decoder.c https://raw.githubusercontent.com/rossumur/espflix/master/src/sbc_decoder.cpp &&
  curl -fsSL -o sbc_decoder.h https://raw.githubusercontent.com/rossumur/espflix/master/src/sbc_decoder.h &&
  sed -i 's|#define sbc_decoder_h|#define sbc_decoder_h\n#include <stdint.h>|' sbc_decoder.h; } || exit 1
# host test (PC): ./hostbuild.sh && ./vt_host <soubor.ts|ct4|flix:sintel> [sekundy] [out.ppm]   (VT_AUTH=jmeno:heslo)
M=../../pax_mp3radio/libmad
MAD="$M/bit.c $M/decoder.c $M/fixed.c $M/frame.c $M/huffman.c $M/layer12.c $M/layer3.c $M/stream.c $M/synth.c $M/timer.c $M/version.c"
gcc -O2 -w -DVT_HOSTTEST -DFPM_DEFAULT -I $M vt_hosttest.c videotest.c vt_audio.c sbc_decoder.c $MAD -o vt_host -lm
