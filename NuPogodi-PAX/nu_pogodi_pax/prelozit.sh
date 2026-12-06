python3 /home/prolin-xcb-client/client.py ACM0 push gw_fb /data/app/MAINAPP/lib/nupagadi.so
exit 0


rm libosal.so
# arm-none-eabi-gcc -shared -fPIC -I /usr/include/ -o libosal.so  -O3 -fsigned-char -std=c99 8086paxFB.c -nostartfiles -static -DNO_GRAPHICS 

#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ -o libosal.so  -O3 -fsigned-char -std=c99 8086paxFB.c -nostartfiles -static -DNO_GRAPHICS 

#arm-none-eabi-gcc -shared -fPIC -I /usr/include/ -O3 -fsigned-char -std=c99 -DNO_GRAPHICS 8086tiny.c -o libosal.so -nostartfiles -static 
#arm-none-eabi-gcc -shared -fPIC -I /usr/include/ -std=gnu99 -O2 -Wall -Wextra   -D__NO_LONG_DOUBLE_MATH=1 -D__NO_FLOAT128=1 -D__NO_FLOAT64X=1 -DNO_FLOAT128_SUPPORT=1  -o libosal.so 8086tiny.c

#arm-none-linux-gnueabi-gcc 

arm-none-eabi-gcc -Os -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter -nostartfiles -shared   -c -o cpu/core.o cpu/core.c
arm-none-eabi-gcc -Os -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter -nostartfiles -shared   -c -o cpu/operations.o cpu/operations.c
arm-none-eabi-gcc -Os -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter -nostartfiles -shared   -c -o device/graphic.o device/graphic.c
arm-none-eabi-gcc -Os -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter -nostartfiles -shared   -c -o device/rom.o device/rom.c
arm-none-eabi-gcc -Os -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter -nostartfiles -shared   -c -o device/system.o device/system.c
arm-none-eabi-gcc -Os -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter -nostartfiles -shared   -c -o linux_main.o linux_main.c
arm-none-eabi-gcc -Os -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter -nostartfiles -shared -o gw_fb cpu/core.o cpu/operations.o device/graphic.o device/rom.o device/system.o linux_main.o

python3 /home/prolin-xcb-client/client.py ACM0 push gw_fb /data/app/MAINAPP/lib/nupagadi.so


