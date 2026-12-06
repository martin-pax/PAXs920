#python3 ../client.py ACM0 pull /data/app/MAINAPP/lib/libosal.so libosal.so.original
arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ -o zxem z80emu.c zxem.c pax.c -nostartfiles -static
python3 ../client.py ACM0 push manic.sna /data/app/MAINAPP/manic.sna
python3 ../client.py ACM0 push zx48.rom /data/app/MAINAPP/zx48.rom
python3 ../client.py ACM0 push zxem /data/app/MAINAPP/lib/libosal.so
python3 ../client.py ACM0 push zxem /data/app/MAINAPP/libosal.so

