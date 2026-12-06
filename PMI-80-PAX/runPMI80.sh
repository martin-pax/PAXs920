
arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o ePMI80.so PMI.c -nostartfiles -static 

python3 ../client.py ACM0 push ePMI80.so /data/app/MAINAPP/lib/PMI80.so
#python3 ../client.py ACM0 push PMI80_rom.h /data/app/MAINAPP/PMI80_rom.h
#python3 ../client.py ACM0 push megaROM2.h /data/app/MAINAPP/megaROM2.h


