rm mikrosoft.so

arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o mikrosoft.so mikrosoft.c -nostartfiles -static 

python3 /home/prolin-xcb-client/client.py ACM0 push mikrosoft.so /data/app/MAINAPP/lib/playwav.so
python3 /home/prolin-xcb-client/client.py ACM0 push mikrosoft.so /data/app/MAINAPP/lib/microsfot.so


