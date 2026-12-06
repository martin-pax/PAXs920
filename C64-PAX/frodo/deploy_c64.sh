#!/bin/sh
# deploy_c64.sh - nahraje C64 emulator (Frodo Lite) na PAX pres USB (client.py/ADB).
#   lib/emulC64.so  = emulator (spousti se z menu: STRANKA 4 -> klavesa 6)
#   lib/hodiny.so   = upravene menu (str.4 polozka 6 = "C64 emulator")
#   c64/*.{prg,d64,t64,tap} = hry
#
# Pouziti (z adresare AI/frodo):  ./deploy_c64.sh [TTY]      (default ACM0)
# POZOR: s pripojenou OTG klavesnici USB-ADB nejede (jeden USB port) -> klavesnici
#        pri nahravani ODPOJ; po nahrani zase pripoj.
# POZN: ROMy netreba - Frodo ma vestavene (Kernal/Basic/Char). Adresar c64/ musi
#       na PAXu existovat (uz by mel; pripadne vytvor pres telnet/ssh: mkdir ...).
set -e
cd "$(dirname "$0")"
TTY=${1:-ACM0}
CLIENT=../../client.py
APP=/data/app/MAINAPP

push(){ echo "  $1 -> $2"; python3 "$CLIENT" "$TTY" push "$1" "$2" >/dev/null; }

[ -f emulC64.so ] || cp c64frodo.so emulC64.so

echo "=========================================="
echo "  C64 emulator (Frodo Lite) -> PAX ($TTY)"
echo "=========================================="
echo "[1/3] emulator -> lib/emulC64.so"
push emulC64.so "$APP/lib/emulC64.so"

echo "[2/3] menu -> lib/hodiny.so  (str.4 / 6 = C64 emulator)"
push ../../HODINy/hodiny.so "$APP/lib/hodiny.so"

echo "[3/3] hry -> c64/"
for f in games/*.prg games/*.d64 games/*.t64 games/*.tap; do
    [ -f "$f" ] || continue
    push "$f" "$APP/c64/$(basename "$f")"
done

echo "=== kontrola ==="
python3 "$CLIENT" "$TTY" ls "$APP/lib"  | grep -iE 'emulC64|hodiny' || true
python3 "$CLIENT" "$TTY" ls "$APP/c64"  || true

echo "=========================================="
echo "  Hotovo. Na PAXu: STRANKA 4 -> klavesa 6 = C64 emulator"
echo "  (menu C64: 6/4 vyber, Zel spustit, X konec;"
echo "   prepinac Klavesnice PSANI/buffer vs HRA/matice)"
echo "=========================================="
