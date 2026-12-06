#!/bin/sh
# runupload.sh — nahraje PC XT emulator (Faux86) na PAX:
#   pc.so -> slot PMI80.so, ROM soubory + obrazy disku -> /data/app/MAINAPP/pc/
# Spoustej z adresare AI/pc:  ./runupload.sh [TTY]   (default ACM0)
#
# Adresar pc/ musi na PAXu existovat. Bud rucne pres telnet (port 2323):
#     mkdir /data/app/MAINAPP/pc ;
# nebo nastav PAX_IP=<ip> a skript ho zalozi sam pres nc.
# HDD obrazy se NENAHRAVAJI - na PAXu neni misto. Bootuje se z diskety A:.
set -e
cd "$(dirname "$0")"

TTY=${1:-ACM0}
APP=/data/app/MAINAPP
DIR=$APP/pc
SLOT=$APP/lib/PMI80.so
D=Faux86-remake/data
IMG_FD=../../8086tiny/8086tiny-VHB2/freedos.img
IMG_GAMES=../../8086tiny/8086tiny-VHB2/622games.img

push(){
    echo "  $1 -> $2"
    python3 ../../client.py "$TTY" push "$1" "$2" >/dev/null
}

echo "=========================================="
echo "  PAX PC XT (Faux86) upload ($TTY)"
echo "=========================================="

if [ -n "$PAX_IP" ]; then
    echo "[0] mkdir $DIR pres telnet $PAX_IP:2323"
    printf 'mkdir -p %s ;\n' "$DIR" | nc -q 2 "$PAX_IP" 2323 >/dev/null || echo "  (telnet nedostupny, zaloz rucne)"
fi

[ -f pc.so ] || { echo "[0] pc.so chybi, prekladam ..."; make; }

echo "[1/3] Emulator"
push pc.so "$SLOT"

echo "[2/3] ROM (BIOS, VGA BIOS, font, ROM BASIC)"
push $D/pcxtbios.bin "$DIR/pc_bios.bin"
push $D/videorom.bin "$DIR/pc_video.bin"
push $D/asciivga.dat "$DIR/pc_ascii.dat"
push $D/rombasic.bin "$DIR/pc_basic.bin"

echo "[3/3] Diskety A:"
push "$IMG_FD" "$DIR/pc_fd.img"
[ -f "$IMG_GAMES" ] && push "$IMG_GAMES" "$DIR/games622.img"


echo "=== overeni na PAXu (velikosti) ==="
python3 ../../client.py "$TTY" ls "$APP/lib" | grep PMI80.so
python3 ../../client.py "$TTY" ls "$DIR"

echo "=========================================="
echo "  Hotovo. Na PAXu spust slot PMI80."
echo "=========================================="
