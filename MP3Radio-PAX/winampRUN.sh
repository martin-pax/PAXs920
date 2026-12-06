#!/bin/sh
echo nahrajeme WINAMP

rm winamp.so 
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ radiodisplay.c -o radiodisplay.so  -O3 -fsigned-char -std=c99 -nostartfiles -static -DNO_GRAPHICS -DAXTLS_EMBEDDED

#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/ radiodisplay.c -o radiodisplay.so -O3 -fsigned-char -std=c99 -nostartfiles -static -DNO_GRAPHICS -DAXTLS_EMBEDDED

arm-none-eabi-gcc -shared -fPIC -Wall -I /usr/arm-linux-gnueabi/include/ winamp.c -o winamp.so -nostartfiles -static

#arm-none-eabi-gcc -shared -fPIC -O2 -std=gnu99 \
#  -DAXTLS_EMBEDDED -DNO_SSL_VERSION_LOG \
#  -Wl,--unresolved-symbols=ignore-in-shared-libs \
#  -o libosal.so  httpsGET.c

#arm-linux-gnueabihf-gcc -O2 -std=c99 -shared -fPIC httpswget.c -o httpswget.so -nostartfiles
#arm-linux-gnueabi-gcc httpswget.c -o httpswget.so -static -nostartfiles -ffreestanding -std=c99



python3 /home/prolin-xcb-client/client.py ACM0 push winamp.so /data/app/MAINAPP/lib/so/winamp.so

exit 0
#!/bin/bash
# Nahraje všechny RAW soubory z adresáře skin přes Python klienta

SRC_DIR="skin"
DST_DIR="/data/app/MAINAPP/skin"

for file in "$SRC_DIR"/*.raw; do
    [ -f "$file" ] || continue
    echo "[rename] $file  "$file")"
    mv $file $file.bmp
done

for file in "$SRC_DIR"/*.bmp; do
    [ -f "$file" ] || continue
    echo "[UPLOAD] $file -> $DST_DIR/$(basename "$file")"
    python3 /home/prolin-xcb-client/client.py ACM0 push "$file" "$DST_DIR/$(basename "$file")"
done

echo "[UPLOAD] done."


echo "✅ Hotovo: mp3radio připraveno"

exit 0

# stáhni .wsz (příklad)
wget https://archive.org/download/winampskin_Winamp_Classic/Winamp_Classic_CM.wsz -O Winamp_Classic_CM.wsz

# rozbal
unzip Winamp_Classic_CM.wsz -d winamp_skin
ls winamp_skin
# v adresáři najdeš MAIN.bmp, CBUTTONS.bmp, POSBAR.bmp, NUMBERS.bmp atd.



mkdir -p skin
python3 convert_to_rgb565.py winamp_skin/MAIN.bmp skin/main_rgb565.raw 275 116
# pro posbar (např. rozměr 243x8 — podle skinu, uprav podle skutečného rozměru posbaru)
python3 convert_to_rgb565.py winamp_skin/POSBAR.bmp skin/posbar_rgb565.raw 243 8
# pro tlačítka (uprav rozměry podle toho, co soubor obsahuje)
python3 convert_to_rgb565.py winamp_skin/CBUTTONS.bmp skin/buttons_rgb565.raw 128 48



