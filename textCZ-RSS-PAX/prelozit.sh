arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ -o rss.so rssCesky.c -nostartfiles -static
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ -o privesc.so keypad.c -nostartfiles -static
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ -o privesc.so tcpsh2.c -nostartfiles -static
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ -o privesc.so sound.c -nostartfiles -static
#python3 /home/tp/prolin-xcb-client/client.py ACM0 push privesc.so /data/app/MAINAPP/lib/libosal.so
python3 /home/tp/prolin-xcb-client/client.py ACM0 push rss.so /data/app/MAINAPP/lib/so/rss.so


