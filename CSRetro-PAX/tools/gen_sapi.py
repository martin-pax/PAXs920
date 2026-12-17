#!/usr/bin/env python3
# gen_sapi.py - sapi_roms.c pro SAPI-1 (sestava V) z repozitare SAPIemu (M. Lukasek, GPL-3.0):
#   python3 tools/gen_sapi.py <SAPIemu> [--games] > sapi_roms.c
# JPR-1V EEPROM (MikroBIOS 3.0 + ECMON IDE-1), znakovy generator AND-1V, s --games i RAM disk ZRD-1V s CP/M a BomberNetem (zlib).
import sys, zlib
def arr(name, data):
    out = ["const unsigned char %s[%d] = {" % (name, len(data))]
    for i in range(0, len(data), 24): out.append("    " + ",".join("0x%02X" % b for b in data[i:i+24]) + ",")
    out.append("};"); return "\n".join(out)
src = sys.argv[1]; games = "--games" in sys.argv
rom = open(src + "/roms/jpr-1v/JPR-1V_28C64_MikroBIOS_ECMON.bin", "rb").read()
font = open(src + "/roms/and-1v/font_and1v22_1024.bin", "rb").read()
print("// sapi_roms.c - SAPI-1 V: JPR-1V EEPROM (MikroBIOS 3.0, ECMON IDE-1), font AND-1V; zdroj SAPIemu (github.com/mlukasek/SAPIemu)")
print(arr("sapi_eeprom", rom)); print(arr("sapi_font", font))
if games:
    disk = open(src + "/media/zrmd-1/bombernet.bin", "rb").read()
    z = zlib.compress(disk, 9)
    print("// RAM disk ZRD-1V: CP/M + BomberNet 0.3.0 (SAPI-BomberNet, M. Lukasek; jadro BomberNet M. Matyas)")
    print(arr("sapi_disk_z", z)); print("const unsigned sapi_disk_z_len = %d, sapi_disk_len = %d;" % (len(z), len(disk)))
else:
    print("const unsigned char sapi_disk_z[1] = {0};\nconst unsigned sapi_disk_z_len = 0, sapi_disk_len = 0;")
