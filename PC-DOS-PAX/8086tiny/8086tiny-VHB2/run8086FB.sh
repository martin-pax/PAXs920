rm libosal.so
arm-none-eabi-gcc -shared -fPIC -I /usr/include/ -o libosal.so  -O3 -fsigned-char -std=c99 8086paxFB.c -nostartfiles -static -DNO_GRAPHICS 
python3 /home/prolin-xcb-client/client.py ACM0 push libosal.so /data/app/MAINAPP/lib/PMI80.so
python3 /home/prolin-xcb-client/client.py ACM0 push bios.bin /data/app/MAINAPP/bios.bin
python3 /home/prolin-xcb-client/client.py ACM0 push fd.img /data/app/MAINAPP/fd.img
