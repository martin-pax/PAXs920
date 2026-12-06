#!/bin/sh
# runupload.sh — nahraje C64 emulator na PAX.
#   c64.so            -> slot /data/app/MAINAPP/lib/PMI80.so  (testovaci slot, jako genesis/pc)
#   ROMy + hry        -> /data/app/MAINAPP/c64/
#
# Dva rezimy prenosu:
#   SSH (bez USB, doporuceno):   ./runupload.sh ssh <IP>    napr. ./runupload.sh ssh 192.168.1.54
#   ACM (USB serial, fallback):  ./runupload.sh acm [TTY]   napr. ./runupload.sh acm ACM0
#
# SSH pouziva klic z ../root-ssh/ssh-keys/pax_ed25519 a login MAINAPP@<IP>.
# (dropbear nema scp applet -> prenos pres `ssh ... 'cat > soubor'`.)
set -e
cd "$(dirname "$0")"

APP=/data/app/MAINAPP
DIR=$APP/c64
SLOT=$APP/lib/PMI80.so
KEY=../root-ssh/ssh-keys/pax_ed25519

[ -f c64.so ] || { echo "c64.so chybi, prekladam..."; make; }

MODE=${1:-ssh}

if [ "$MODE" = "ssh" ]; then
    IP=$2
    [ -n "$IP" ] || { echo "pouziti: ./runupload.sh ssh <IP>"; exit 1; }
    SSH="ssh -i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null MAINAPP@$IP"
    put(){  # put <lokalni> <vzdaleny>
        echo "  $1 -> $2 ($(stat -c%s "$1") B)"
        $SSH "cat > '$2'" < "$1"
    }
    echo "=== SSH upload na $IP ==="
    $SSH "mkdir -p '$DIR'"
    put c64.so "$SLOT"
    put roms/c64_kernal.bin "$DIR/c64_kernal.bin"
    put roms/c64_basic.bin  "$DIR/c64_basic.bin"
    put roms/c64_char.bin   "$DIR/c64_char.bin"
    i=1
    for f in games/*.prg; do
        [ -f "$f" ] || break
        put "$f" "$DIR/game$i.prg"; i=$((i+1))
        [ $i -gt 6 ] && break
    done
    echo "=== kontrola ==="
    $SSH "ls -l '$SLOT' '$DIR'"

elif [ "$MODE" = "acm" ]; then
    TTY=${2:-ACM0}
    push(){ echo "  $1 -> $2"; python3 ../../client.py "$TTY" push "$1" "$2" >/dev/null; }
    echo "=== ACM upload ($TTY) ==="
    echo "POZN: adresar $DIR musi na PAXu existovat (client.py nema mkdir)."
    push c64.so "$SLOT"
    push roms/c64_kernal.bin "$DIR/c64_kernal.bin"
    push roms/c64_basic.bin  "$DIR/c64_basic.bin"
    push roms/c64_char.bin   "$DIR/c64_char.bin"
    i=1
    for f in games/*.prg; do
        [ -f "$f" ] || break
        push "$f" "$DIR/game$i.prg"; i=$((i+1))
        [ $i -gt 6 ] && break
    done
    python3 ../../client.py "$TTY" ls "$DIR"
else
    echo "neznamy rezim '$MODE' (ssh | acm)"; exit 1
fi

echo "=========================================="
echo "  Hotovo. Na PAXu spust slot PMI80 (zatim testovaci slot)."
echo "=========================================="
