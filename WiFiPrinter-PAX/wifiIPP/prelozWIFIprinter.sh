rm wifi.so
echo xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx
echo
echo Tohle je wifi tisk na IPP
echo
echo xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx
arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o wifiIPP.so wifiIPP.c -nostartfiles -static 

python3 /home/prolin-xcb-client/client.py ACM0 push wifiIPP.so /data/app/MAINAPP/lib/PMI80.so

