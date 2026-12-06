#!/bin/sh
echo nahrajeme display pro radio

rm pokus_mp3radio_final.so 

arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ pokus_mp3radio_final.c -o pokus_mp3radio_final.so -nostartfiles -static

#arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ pax_mp3radio.c -o pokus_mp3radio_final.so -nostartfiles -static

#arm-none-eabi-gcc -shared -fPIC -O2 -std=gnu99 \
#  -DAXTLS_EMBEDDED -DNO_SSL_VERSION_LOG \
#  -Wl,--unresolved-symbols=ignore-in-shared-libs \
#  -o libosal.so  httpsGET.c

#arm-linux-gnueabihf-gcc -O2 -std=c99 -shared -fPIC httpswget.c -o httpswget.so -nostartfiles
#arm-linux-gnueabi-gcc httpswget.c -o httpswget.so -static -nostartfiles -ffreestanding -std=c99



python3 /home/prolin-xcb-client/client.py ACM0 push pokus_mp3radio_final.so /data/app/MAINAPP/lib/so/pax_mp3radio.so



echo "✅ Hotovo: mp3radio připraveno"

