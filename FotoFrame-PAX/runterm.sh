

arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o tinyterm.so tinyterm.c -nostartfiles -static 

python3 /home/prolin-xcb-client/client.py ACM0 push tinyterm.so /data/app/MAINAPP/lib/tinyterm.so


