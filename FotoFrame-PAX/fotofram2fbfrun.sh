rm png2FBFER.so

arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o png2FBFER.so png2FBFER.c -nostartfiles -static 

python3 /home/prolin-xcb-client/client.py ACM0 push png2FBFER.so /data/app/MAINAPP/lib/playwav.so

python3 /home/prolin-xcb-client/client.py ACM0 push 2xColumbia.bmp /data/app/MAINAPP/tygr2.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push tygr.bmp /data/app/MAINAPP/tygr.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push gumacik.bmp /data/app/MAINAPP/gumacik.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push sindikat.bmp /data/app/MAINAPP/sindikat.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push karty.bmp /data/app/MAINAPP/karty.bmp
python3 /home/prolin-xcb-client/client.py ACM0 push QR320x240.bmp /data/app/MAINAPP/QR320x240.bmp
