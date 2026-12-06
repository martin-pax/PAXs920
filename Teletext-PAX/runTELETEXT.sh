rm libosal.so
arm-none-eabi-gcc  -shared -fPIC -I /usr/include/ -o libosal.so  -O3 -fsigned-char -std=c99 TELETEXT.c -nostartfiles -static -DNO_GRAPHICS 
python3 /home/prolin-xcb-client/client.py ACM0 push libosal.so /data/app/MAINAPP/lib/so/teletext.so

