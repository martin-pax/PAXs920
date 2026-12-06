#!/bin/sh


rm SDR.so 
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ -o libosal.so  -O3 -fsigned-char -std=c99 httpsGET.c -nostartfiles -static -DNO_GRAPHICS -DAXTLS_EMBEDDED


#arm-linux-gnueabihf-gcc SDRtest.c -o libosal.so  -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -O3 -fsigned-char -std=c99 -nostartfiles -static -DNO_GRAPHICS -DAXTLS_EMBEDDED

#arm-linux-gnueabihf-gcc -shared -fPIC -nostartfiles SDRtest.c -o SDR.so

arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ -o SDR.so SDRtest.c -nostartfiles -static
python3 /home/prolin-xcb-client/client.py ACM0 push SDR.so /data/app/MAINAPP/lib/PMI80.so


echo "✅ Hotovo: SDR připraven"

