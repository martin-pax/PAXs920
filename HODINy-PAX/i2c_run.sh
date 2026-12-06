rm privesc.so

arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o privesc.so i2c.c -nostartfiles -static 

python3 /home/prolin-xcb-client/client.py ACM0 push privesc.so /data/app/MAINAPP/lib/libosal.so
#python3 /home/prolin-xcb-client/client.py ACM0 push Loader /data/app/MAINAPP/Loader


