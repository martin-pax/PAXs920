#!/bin/sh
# Winamp 2 (skiny .wsz) + libmad (celociselny MP3 dekoder, FPM_ARM) -> lib/so/winamp.so (hodiny: stranka 3, klavesa 2)
# ./winamp2RUN.sh [push] [port]
M=libmad
MAD="$M/bit.c $M/decoder.c $M/fixed.c $M/frame.c $M/huffman.c $M/layer12.c $M/layer3.c $M/stream.c $M/synth.c $M/timer.c $M/version.c $M/imdct_l_arm.S"
# internetove radio: ../textCZ/https_get.c (http + https, ICY stream) + mbedTLS 4 (stejne jako RSS / VideoTEST)
T=../AIRradarHTTPS/mbed/pax-terminal/external/mbedtls
TLS_INC="-I $T/include -I $T/tf-psa-crypto/include -I $T/tf-psa-crypto/drivers/builtin/include"
TLS_LIB="$T/build/library/libmbedtls.a $T/build/library/libmbedx509.a $T/build/library/libmbedcrypto.a"
arm-none-eabi-gcc -shared -fPIC -O2 -marm -mcpu=arm1136j-s -Wall -Wno-unused-function -I /usr/arm-linux-gnueabi/include/ -I ../textCZ -I $M $TLS_INC \
    -DFPM_ARM -DOPT_SPEED -DASO_IMDCT \
    winamp2.c ../textCZ/puff.c ../textCZ/https_get.c ../AIRradarHTTPS/mbed/pax-terminal/wifiupdate/mbedtls_entropy.c $MAD $TLS_LIB \
    -o winamp2.so -nostartfiles -static -lm || exit 1
ls -l winamp2.so
arm-none-eabi-nm -D winamp2.so | awk '$1=="U"{print $2}' | grep -E -x "stat|lstat|fstat|stat64|__xstat" && echo "!!! stat import - na PAXu neexistuje"
if [ "$1" = "push" ]; then
    P=${2:-ACM0}
    python3 ../client.py $P push winamp2.so /data/app/MAINAPP/lib/so/winamp.so
fi
