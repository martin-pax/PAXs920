
arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ -o ATM.so ATMlcd.c -nostartfiles -static
python3 /home/tp/prolin-xcb-client/client.py ACM0 push ATM.so /data/app/MAINAPP/lib/so/ATM.so


