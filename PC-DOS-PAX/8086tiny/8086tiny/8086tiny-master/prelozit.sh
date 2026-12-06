arm-none-eabi-gcc -shared -fPIC -o libosal.so 8086tiny.c -I/usr/include -nostartfiles -static
python3 /home/prolin-xcb-client/client.py ACM0 push libosal.so /data/app/MAINAPP/lib/playwav.so

