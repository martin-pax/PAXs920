#!/bin/sh

echo "🛠️ Spouštím kompilaci radio_app jako sdílená knihovna (radiodisplay.so)"

# Vyčistění staré knihovny
rm -f radiodisplay.so

# POUŽITÍ SPRÁVNÉHO CROSS-KOMPILÁTORU A VŠECH SOUBORŮ VČETNĚ font.c
arm-linux-gnueabi-gcc -shared -fPIC -o radiodisplay.so main.c fb.c kbd.c ui.c audio.c font.c -I /usr/arm-linux-gnueabi/include/ -O3 -fsigned-char -std=c99 -Wall -Wextra -lminimp3 -lm -lrt -lpthread


if [ $? -eq 0 ]; then
    echo "✅ Kompilace radiodisplay.so proběhla úspěšně."
    
    # Krok pro nahrání (z tvého původního skriptu)
    echo "☁️ Nahrávám radiodisplay.so do /data/app/MAINAPP/lib/PMI80.so"
    python3 /home/prolin-xcb-client/client.py ACM0 push radiodisplay.so /data/app/MAINAPP/lib/PMI80.so
    
    echo "🚀 Hotovo: mp3radio připraveno"
else
    echo "❌ Chyba kompilace. Zkontroluj výpis chyb GCC."
fi
