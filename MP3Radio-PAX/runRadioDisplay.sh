#!/bin/sh
echo nahrajeme display pro radio

rm radiodisplay.so 
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ radiodisplay.c -o radiodisplay.so  -O3 -fsigned-char -std=c99 -nostartfiles -static -DNO_GRAPHICS -DAXTLS_EMBEDDED

#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ radiodisplay.c -o radiodisplay.so -O3 -fsigned-char -std=c99 -nostartfiles -static -DNO_GRAPHICS -DAXTLS_EMBEDDED

arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ radiodisplay.c -o radiodisplay.so -nostartfiles -static

#arm-none-eabi-gcc -shared -fPIC -O2 -std=gnu99 \
#  -DAXTLS_EMBEDDED -DNO_SSL_VERSION_LOG \
#  -Wl,--unresolved-symbols=ignore-in-shared-libs \
#  -o libosal.so  httpsGET.c

#arm-linux-gnueabihf-gcc -O2 -std=c99 -shared -fPIC httpswget.c -o httpswget.so -nostartfiles
#arm-linux-gnueabi-gcc httpswget.c -o httpswget.so -static -nostartfiles -ffreestanding -std=c99



python3 /home/prolin-xcb-client/client.py ACM0 push radiodisplay.so /data/app/MAINAPP/lib/PMI80.so


echo "✅ Hotovo: mp3radio připraveno"

