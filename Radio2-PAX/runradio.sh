#!/bin/sh

echo "🛠️ Spouštím kompilaci radio_app jako sdílená knihovna (radiodisplay.so)"

# Vyčistění staré knihovny
rm -f radiodisplay.so

# POZOR: POUŽIJ SPRÁVNÝ CROSS-KOMPILÁTOR. Předpokládám arm-linux-gnueabi-gcc.
# Používáme:
# 1. -shared: Vytvořit sdílenou knihovnu namísto spustitelného souboru.
# 2. -fPIC: Vytvořit Pozičně Nezávislý Kód (nutné pro .so).
# 3. -O3 -fsigned-char -std=c99: Optimalizace a standardy.
# 4. Všechny .c soubory, které tvoří tvůj program.
# 5. Všechny externí knihovny (-lminimp3, -lm, atd.).

arm-linux-gnueabi-gcc -shared -fPIC \
-o radiodisplay.so \
main.c fb.c kbd.c ui.c audio.c \
-I /usr/arm-linux-gnueabi/include/ \
-O3 -fsigned-char -std=c99 -Wall -Wextra \
-lminimp3 -lm -lrt -lpthread


if [ $? -eq 0 ]; then
    echo "✅ Kompilace radiodisplay.so proběhla úspěšně."
    
    # Nahrání na cílové zařízení
    echo "☁️ Nahrávám radiodisplay.so do /data/app/MAINAPP/lib/PMI80.so"
    python3 /home/prolin-xcb-client/client.py ACM0 push radiodisplay.so /data/app/MAINAPP/lib/PMI80.so
    
    echo "🚀 Hotovo: mp3radio připraveno"
else
    echo "❌ Chyba kompilace. Zkontroluj výpis chyb GCC."
fi
