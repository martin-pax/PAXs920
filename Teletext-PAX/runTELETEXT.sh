#!/bin/sh
# Teletext v2: primo HTTPS (mbedTLS) + WebP (simplewebp), bez proxy
M=../AIRradarHTTPS/mbed/pax-terminal/external/mbedtls
arm-none-eabi-gcc -shared -fPIC -O2 -fsigned-char -std=gnu99 -w -I /usr/arm-linux-gnueabi/include/ \
    -I $M/include -I $M/tf-psa-crypto/include -I $M/tf-psa-crypto/drivers/builtin/include \
    -o teletext.so TELETEXT.c ../textCZ/https_get.c ../textCZ/puff.c ../AIRradarHTTPS/mbed/pax-terminal/wifiupdate/mbedtls_entropy.c \
    $M/build/library/libmbedtls.a $M/build/library/libmbedx509.a $M/build/library/libmbedcrypto.a -nostartfiles -static -lm
ls -l teletext.so
[ "$1" = "push" ] && python3 /home/tp/prolin-xcb-client/client.py ${2:-ACM0} push teletext.so /data/app/MAINAPP/lib/so/teletext.so
