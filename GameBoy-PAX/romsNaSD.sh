#!/bin/bash
# Nahraje vsechny soubory z adresare roms (nebo z adresare v 1. parametru)
# na SD kartu PAXu do /mnt/sdcard/ROMS pres seriovou linku ACM0.
# Pouziti: ./romsNaSD.sh            (adresar ./roms)
#          ./romsNaSD.sh ~/hry/gba  (jiny adresar)
DIR="${1:-roms}"
CLIENT="$(dirname "$(readlink -f "$0")")/../client.py"

for f in "$DIR"/*; do
    [ -f "$f" ] || continue
    name="$(basename "$f")"
    echo "Nahravam $name ..."
    python3 "$CLIENT" ACM0 push "$f" "/mnt/sdcard/ROMS/$name"
done

python3 "$CLIENT" ACM0 ls /mnt/sdcard/ROMS
