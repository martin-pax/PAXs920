#!/bin/sh
# Nahraje GBA emulator (gba.so -> slot PAXGBCold.so = menu str. 2, polozka 9)
# a hry z roms/ do /data/app/MAINAPP/lib/roms/ na PAXu (pres seriovou linku ACM0).
cd "$(dirname "$0")"
C="python3 ../client.py ACM0"
echo "Nahravam gba.so ..."
$C push gba.so /data/app/MAINAPP/lib/PAXGBCold.so
for f in roms/*.gba roms/*.gb roms/*.gbc; do
    echo "Nahravam $f ..."
    $C push "$f" "/data/app/MAINAPP/lib/roms/$(basename "$f")"
done
$C ls /data/app/MAINAPP/lib/roms
echo "Hotovo. Na PAXu: menu str. 2 -> (9)."
