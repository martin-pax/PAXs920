rm libosal.so
# arm-none-eabi-gcc -shared -fPIC -I /usr/include/ -o libosal.so  -O3 -fsigned-char -std=c99 8086paxFB.c -nostartfiles -static -DNO_GRAPHICS 
arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ -o libosal.so  -O3 -fsigned-char -std=c99 8086paxFB.c -nostartfiles -static -DNO_GRAPHICS 

#arm-none-eabi-gcc -shared -fPIC -I /usr/include/ -O3 -fsigned-char -std=c99 -DNO_GRAPHICS 8086tiny.c -o libosal.so -nostartfiles -static 
#arm-none-eabi-gcc -shared -fPIC -I /usr/include/ -std=gnu99 -O2 -Wall -Wextra   -D__NO_LONG_DOUBLE_MATH=1 -D__NO_FLOAT128=1 -D__NO_FLOAT64X=1 -DNO_FLOAT128_SUPPORT=1  -o libosal.so 8086tiny.c
python3 /home/prolin-xcb-client/client.py ACM0 push libosal.so /data/app/MAINAPP/lib/PMI80.so

python3 /home/prolin-xcb-client/client.py ACM0 push 622games.img /data/app/MAINAPP/fd.img
python3 /home/prolin-xcb-client/client.py ACM0 push bios.bin /data/app/MAINAPP/bios.bin


