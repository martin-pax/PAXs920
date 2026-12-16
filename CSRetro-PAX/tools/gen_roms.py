#!/usr/bin/env python3
"""gen_roms.py - sestavi cr_roms.c (ROM a ukazky zabudovane do csretro.so) z rozbalenych repozitaru
puvodnich webovych / Java emulatoru.

  python3 tools/gen_roms.py --ondra DIR --pmd85 DIR --mato DIR --iq151 DIR --tns DIR [--games] > cr_roms.c

DIR = koren rozbaleneho repozitare (ondraspo186-main, pmd85-main, mato-main, iq151-main, TNS-main).
Bez --games se hry a diskety (Ondra mezi balvany, Hlipa, ROM s hrami Mata, diskety TNS) NEvlozi:
misto nich vzniknou prazdna pole s delkou 0 a emulator je v menu jen nenabidne / ohlasi, ze chybi.
Systemove ROM (monitory, BASIC, boot ROM TNS, znakove sady) jsou potreba vzdy.
"""
import argparse, os, sys, zlib

def arr(out, name, data, with_len):
    if not data:
        out.write('const unsigned char %s[1] = { 0 };\n' % name)
    else:
        out.write('const unsigned char %s[%d] = {\n' % (name, len(data)))
        for i in range(0, len(data), 24):
            out.write(','.join(str(x) for x in data[i:i + 24]) + ',\n')
        out.write('};\n')
    if with_len:
        out.write('const unsigned %s_len = %d;\n' % (name, len(data)))

def main():
    ap = argparse.ArgumentParser()
    for k in ('ondra', 'pmd85', 'mato', 'iq151', 'tns'):
        ap.add_argument('--' + k, required=True)
    ap.add_argument('--games', action='store_true', help='vlozit i hry a diskety')
    a = ap.parse_args()
    rd = lambda base, rel: open(os.path.join(base, rel), 'rb').read()
    game = lambda base, rel: rd(base, rel) if a.games else b''
    out = sys.stdout
    out.write('// cr_roms.c - generovano tools/gen_roms.py%s. Autorska prava viz licence/.\n' % (' --games' if a.games else ''))
    for n in ('ViLi_v27', 'ViLi_v25', 'TESLA_V5', 'BASICEXP_V5', 'PLUS'):
        for s in 'ab':
            arr(out, 'ondra_%s_%s' % (n.lower(), s), rd(a.ondra, 'roms/Ondra_%s_%s.rom' % (n, s)), True)
    for n in ('monit1', 'monit2', 'monit2A', 'monit3'):
        arr(out, 'pmd_' + n.lower(), rd(a.pmd85, 'roms/%s.rom' % n), True)
    for n in ('basic1', 'basic2', 'basic2A', 'basic3'):
        arr(out, 'pmd_' + n.lower(), rd(a.pmd85, 'modules/%s.rmm' % n), True)
    arr(out, 'pmd_demo', rd(a.pmd85, 'tapes/demo.pmd'), True)                 # MIT (test/makedemo.mjs)
    arr(out, 'ondra_demo', game(a.ondra, 'bins/Ondra_mezi_balvany_OndraSD.bin'), True)
    arr(out, 'mato_basic', rd(a.mato, 'roms/Mato-BASIC-G.rom'), False)
    arr(out, 'mato_hry', game(a.mato, 'roms/Mato-hry.rom'), True)
    arr(out, 'iq_monitor', rd(a.iq151, 'roms/Monitor-std.rom'), False)
    arr(out, 'iq_chars', rd(a.iq151, 'roms/chars.bin'), False)
    arr(out, 'iq_basic6', rd(a.iq151, 'modules/Basic6.rom'), False)
    arr(out, 'iq_basicg', rd(a.iq151, 'modules/BasicG.rom'), False)
    arr(out, 'iq_basicg2', rd(a.iq151, 'modules/BasicG2.rom'), False)
    arr(out, 'iq_demo', game(a.iq151, 'bins/hlipa4iq32.hex'), True)
    arr(out, 'tns_boot_gc', rd(a.tns, 'src/roms/bootGC.bin'), False)
    arr(out, 'tns_boot_sc', rd(a.tns, 'src/roms/bootSC.bin'), False)
    arr(out, 'tns_chars', rd(a.tns, 'src/roms/chars.bin'), False)
    arr(out, 'tns_chars_itk', rd(a.tns, 'src/roms/charsITK.bin'), False)
    for name, f in (('tns_disk_demo_z', 'tnsdemo.8sd'), ('tns_disk_testy_z', 'testy.8sd')):
        d = game(a.tns, f)
        arr(out, name, zlib.compress(d, 9) if d else b'', True)

if __name__ == '__main__':
    main()
