#!/bin/sh
# runupload.sh — nahraje PC 386 emulator (tiny386) + Windows 3.1 na PAX:
#   pc386.so -> lib/pc386.so (hodiny: stranka 4, klavesa 2), BIOS + obraz disku -> /data/app/MAINAPP/pc386/
# Spoustej z adresare AI/pc386:  ./runupload.sh [TTY] [img|noimg]   (default ACM0 img)
#
# Adresar pc386/ musi na PAXu existovat - pres telnet (port 2323):
#     mkdir /data/app/MAINAPP/pc386 ;
# Volne misto ukaze hlavni menu emulatoru ("Volno /data: N MB") - over ho pred nahranim
# obrazu (win31.img ~13 MB, UBIFS ho na flash zkomprimuje). "noimg" = jen emulator a BIOS.
set -e
cd "$(dirname "$0")"

TTY=${1:-ACM0}
IMG=${2:-img}
APP=/data/app/MAINAPP
DIR=$APP/pc386
SLOT=$APP/lib/pc386.so   # hodiny: stranka 4, klavesa 2

push(){
    echo "  $1 -> $2"
    python3 ../../client.py "$TTY" push "$1" "$2" >/dev/null
}

echo "=========================================="
echo "  PAX PC 386 (tiny386) upload ($TTY)"
echo "=========================================="

[ -f pc386.so ] || { echo "[0] pc386.so chybi, prekladam ..."; make; }
[ "$IMG" = "img" ] && [ ! -f win31.img ] && { echo "[0] win31.img chybi: ./mkwinimg.sh winsrc/Win win31.img \"\" lite"; exit 1; }

echo "[1/3] Emulator"
push pc386.so "$SLOT"

echo "[2/3] BIOS (SeaBIOS + VGA BIOS z tiny386)"
push release/tiny386/bios.bin "$DIR/bios.bin"
push release/tiny386/vgabios.bin "$DIR/vgabios.bin"

if [ "$IMG" = "img" ]; then
    echo "[3/3] Disk C: Windows 3.1 ($(($(stat -c%s win31.img) / 1048576)) MB, chvili to trva)"
    push win31.img "$DIR/win31.img"
else
    echo "[3/3] Disk C: preskoceno (noimg)"
fi

echo "=== overeni na PAXu (velikosti) ==="
python3 ../../client.py "$TTY" ls "$APP/lib" | grep pc386.so
python3 ../../client.py "$TTY" ls "$DIR"

echo "=========================================="
echo "  Hotovo. Na PAXu v hodinach: F az na stranku 4, klavesa 2."
echo "=========================================="
