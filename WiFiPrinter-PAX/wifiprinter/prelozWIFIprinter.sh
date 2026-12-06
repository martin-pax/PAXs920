rm wifi.so
echo xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx
echo
echo Tohle je wifi tisk na portu 9100
echo
echo xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx
arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o wifi.so wifi.c -nostartfiles -static 

python3 /home/prolin-xcb-client/client.py ACM0 push wifi.so /data/app/MAINAPP/lib/so/wifiprinter.so

