#!/bin/sh
# mkwinimg.sh — postavi bootovatelny obraz disku C: (MS-DOS 6.22 + Windows 3.1) pro tiny386.
#   ./mkwinimg.sh <adresar_C> <vystup.img> [MB] [lite]
# <adresar_C>  = obsah disku C: z DOSBoxu (AUTOEXEC.BAT, CONFIG.SYS, WINDOWS\...)
# MB           = velikost obrazu (vychozi: obsah + 2 MB rezerva)
# lite         = vyhodit napovedu, tapety, video kodeky, TrueType ... (viz trim_lite)
# Systemove soubory MS-DOS 6.22 (IO.SYS, MSDOS.SYS, COMMAND.COM, WINA20.386), MBR a boot
# sektor se berou z ~/ttgo_vga/hd8_MSDOS622.img. Volne misto je vynulovane (UBIFS ho zkomprimuje).
set -e
SRC=$1; OUT=$2; MB=$3; MODE=$4
DOSIMG=${DOSIMG:-$HOME/ttgo_vga/hd8_MSDOS622.img}
[ -d "$SRC" ] && [ -n "$OUT" ] || { echo "pouziti: $0 <adresar_C> <vystup.img> [MB] [lite]"; exit 1; }
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

# --- pracovni kopie obsahu C: (zdroj se nemeni) ---
cp -r "$SRC" "$W/c"
C="$W/c"
WIN=$(ls -d "$C"/[Ww][Ii][Nn][Dd][Oo][Ww][Ss])
rm -rf "$WIN"/_ISTMP*.DIR "$WIN"/BOOTLOG.TXT
mkdir -p "$WIN/TEMP"

trim_lite(){
    cd "$WIN"
    rm -f *.HLP *.WRI *.BMP *.SCR *.MID ISUN16.EXE MSD.EXE MSD.INI EMM386.EXE RAMDRIVE.SYS
    rm -f SYSTEM/*.TTF SYSTEM/*.FOT
    # video kodeky a MP3/MPEG (Video for Windows) - vcetne radku v SYSTEM.INI
    rm -f SYSTEM/VVDEC16.DLL SYSTEM/MPG4_32.DLL SYSTEM/VCT16151.DLL SYSTEM/IR32.DLL SYSTEM/IR21_R.DLL \
          SYSTEM/ICCVID.DRV SYSTEM/MSVIDC.DRV SYSTEM/MSRLE.DRV SYSTEM/L3DEC16.ACM
    sed -i -e '/^VIDC\./Id' -e '/^AVIVideo=/Id' SYSTEM.INI
    # TrueType vypnout (bez fontu by Windows hlasily chyby)
    sed -i -e '/\.FOT/Id' WIN.INI
    cd - >/dev/null
}
[ "$MODE" = "lite" ] && trim_lite

# --- Windows po startu DOSu rovnou spustit ---
grep -qi '^WIN' "$C/AUTOEXEC.BAT" || printf 'WIN\r\n' >> "$C/AUTOEXEC.BAT"

# --- velikost a geometrie (16 hlav, 63 sektoru) ---
USED=$(du -sk "$C" | cut -f1)
[ -n "$MB" ] || MB=$(( (USED + 1023) / 1024 + 2 ))
CYL=$(( (MB * 2048 + 1007) / 1008 ))
TOTAL=$(( CYL * 1008 ))
PARTS=$(( TOTAL - 63 ))
echo "obsah ${USED} KB -> obraz ${MB} MB (${CYL} cyl x 16 x 63, ${TOTAL} sektoru)"

rm -f "$OUT"
truncate -s $(( TOTAL * 512 )) "$OUT"
dd if="$DOSIMG" of="$W/vbr.bin" bs=512 skip=63 count=1 status=none

# MBR: zavadeci kod MS-DOS + jeden aktivni oddil FAT16 od LBA 63
python3 -I - "$DOSIMG" "$OUT" "$CYL" "$PARTS" <<'EOF'
import sys, struct
dosimg, out, cyl, parts = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
mbr = bytearray(open(dosimg, 'rb').read(512))
mbr[446:510] = bytes(64)
c = cyl - 1
end_chs = bytes([15, 63 | ((c >> 2) & 0xC0), c & 0xFF])
ptype = 0x04 if parts < 65536 else 0x06
mbr[446:462] = bytes([0x80, 1, 1, 0, ptype]) + end_chs + struct.pack('<II', 63, parts)
mbr[510:512] = b'\x55\xaa'
with open(out, 'r+b') as f:
    f.write(mbr)
EOF

IMG="$OUT@@32256"
mformat -i "$IMG" -T $PARTS -h 16 -s 63 -H 63 -B "$W/vbr.bin" ::
# IO.SYS a MSDOS.SYS musi byt prvni v korenovem adresari
for f in IO.SYS MSDOS.SYS COMMAND.COM WINA20.386; do
    mcopy -i "$DOSIMG@@32256" "::/$f" "$W/$f"
    mcopy -i "$IMG" "$W/$f" "::/$f"
done
mattrib -i "$IMG" +s +h +r ::/IO.SYS ::/MSDOS.SYS
mattrib -i "$IMG" +s +h ::/WINA20.386
mcopy -s -i "$IMG" "$C"/* ::/
mlabel -i "$IMG" ::WIN31       # jmenovka az za IO.SYS/MSDOS.SYS
mdir -i "$IMG" :: | tail -2
echo "Hotovo: $OUT ($(stat -c%s "$OUT") B)"
