#!/bin/sh
# RADAR letadel + meteo -> radar.so (hodiny: stranka 4, klavesa 7 = lib/so/radar.so)
# HTTPS: ../../textCZ/https_get.c + puff.c + mbedTLS 4 (AIRradarHTTPS), PNG: stb_image.h
M=../../AIRradarHTTPS/mbed/pax-terminal/external/mbedtls
arm-none-eabi-gcc -shared -fPIC -O2 -fsigned-char -std=gnu99 -w -I /usr/arm-linux-gnueabi/include/ \
    -I $M/include -I $M/tf-psa-crypto/include -I $M/tf-psa-crypto/drivers/builtin/include \
    -o radar.so radar.c ../../textCZ/https_get.c ../../textCZ/puff.c ../../AIRradarHTTPS/mbed/pax-terminal/wifiupdate/mbedtls_entropy.c \
    $M/build/library/libmbedtls.a $M/build/library/libmbedx509.a $M/build/library/libmbedcrypto.a -nostartfiles -static -lm || exit 1
ls -l radar.so
if [ "$1" = "push" ]; then python3 /home/tp/prolin-xcb-client/client.py ${2:-ACM0} push radar.so /data/app/MAINAPP/lib/so/radar.so; fi
