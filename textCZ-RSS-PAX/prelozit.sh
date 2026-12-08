# RSS ctecka s primym HTTPS (mbedTLS 4 z AIRradarHTTPS, ARMv6 soft-float)
M=../AIRradarHTTPS/mbed/pax-terminal/external/mbedtls
arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ -I $M/include -I $M/tf-psa-crypto/include -I $M/tf-psa-crypto/drivers/builtin/include \
    -o rss.so rssCesky.c https_get.c puff.c ../AIRradarHTTPS/mbed/pax-terminal/wifiupdate/mbedtls_entropy.c \
    $M/build/library/libmbedtls.a $M/build/library/libmbedx509.a $M/build/library/libmbedcrypto.a -nostartfiles -static
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ -o privesc.so keypad.c -nostartfiles -static
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ -o privesc.so tcpsh2.c -nostartfiles -static
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ -o privesc.so sound.c -nostartfiles -static
#python3 /home/tp/prolin-xcb-client/client.py ACM0 push privesc.so /data/app/MAINAPP/lib/libosal.so
python3 /home/tp/prolin-xcb-client/client.py ACM0 push rss.so /data/app/MAINAPP/lib/so/rss.so


