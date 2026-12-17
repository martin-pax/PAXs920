#!/usr/bin/env python3
"""gen_ti_roms.py - sestavi ti_roms.c pro ti59.so z repozitare tinue/TI-59-ROM.

  python3 tools/gen_ti_roms.py <TI-59-ROM dir> > ti_roms.c

Dekodovani presne podle Calc-U core/TIRomText.cpp (Datamath "ROM Recorder" text) a core/ModuleFile.cpp
(modul .rom.yaml, kodovani addressed-hex / hex / base64). Firmware a moduly jsou (c) Texas Instruments.
"""
import base64, os, re, sys

def rom_words(text):
    words, in_data = [], False
    for line in re.split(r'\r\n|\n|\r', text):
        s = line.strip(' \t')
        if not in_data:
            if s.startswith('---'): in_data = True
            continue
        if not s or ':' not in s: continue
        addr, rest = s.split(':', 1)
        addr = addr.strip()
        if len(addr) != 4 or not re.fullmatch(r'[0-9A-Fa-f]{4}', addr): continue
        for w in rest.split():
            words.append(int(w.lstrip('+'), 16) & 0x1FFF)
    return words

def const_rows(text):
    rows, in_num = [], False
    for line in re.split(r'\r\n|\n|\r', text):
        s = line.strip(' \t')
        if 'CONSTANT ROM (NUMBER)' in s: in_num = True; continue
        if s.startswith('---'):
            if in_num: break
            continue
        if not in_num or not s or ':' not in s: continue
        addr, hx = s.split(':', 1)
        if not re.fullmatch(r'[+-]?\d+', addr.strip()): continue
        hx = hx.strip()
        if len(hx) != 16: continue
        rows.append([int(c, 16) for c in reversed(hx)])
    return rows

def firmware(base, files, consts):
    w, c = [], []
    for f in files: w += rom_words(open(os.path.join(base, f)).read())
    for f in consts:
        for r in const_rows(open(os.path.join(base, f)).read()): c += r
    assert len(w) == 6144, (files, len(w))
    assert len(c) == 64 * 16, (consts, len(c))
    return w, c

def module(path):
    t = open(path).read()
    name = re.search(r'^module-name:\s*(\S+)', t, re.M).group(1)
    desc = re.search(r'^description:\s*(.+)$', t, re.M).group(1).strip()
    size = int(re.search(r'^\s+size:\s*(\d+)', t, re.M).group(1))
    enc = re.search(r'^\s+encoding:\s*(\S+)', t, re.M).group(1)
    block = t.split('bytes: |', 1)[1]
    lines = [l.strip() for l in block.splitlines() if l.startswith('    ')]
    data = bytearray(size)
    if enc == 'addressed-hex':
        # radky "$XXXX: <az 16 bajtu>" nebo "$XXXX: XX..." = bajt se opakuje az k adrese dalsiho radku (nebo do konce)
        recs = []
        for l in lines:
            m = re.match(r'\$([0-9A-Fa-f]+):\s*(.*)', l)
            if m: recs.append((int(m.group(1), 16), m.group(2).strip()))
        for k, (a, body) in enumerate(recs):
            if body.endswith('...'):
                end = recs[k + 1][0] if k + 1 < len(recs) else size
                v = int(body[:-3], 16)
                for i in range(a, end): data[i] = v
            else:
                for i, b in enumerate(body.split()):
                    if a + i < size: data[a + i] = int(b, 16)
    elif enc == 'hex':
        h = ''.join(lines).replace(' ', '')
        data = bytearray(bytes.fromhex(h))
    else:
        data = bytearray(base64.b64decode(''.join(lines)))
    assert len(data) == size, (path, len(data), size)
    return name, desc, bytes(data)

def carr(out, name, vals, ctype='unsigned char', per=24):
    out.write('const %s %s[%d] = {\n' % (ctype, name, len(vals)))
    for i in range(0, len(vals), per): out.write(','.join(str(v) for v in vals[i:i + per]) + ',\n')
    out.write('};\n')

def main():
    base = sys.argv[1]
    out = sys.stdout
    out.write('// ti_roms.c - generovano tools/gen_ti_roms.py z tinue/TI-59-ROM. Firmware a moduly (c) Texas Instruments.\n')
    w, c = firmware(base, ['dumps/ti59/TMC0582.txt', 'dumps/ti59/TMC0583.txt', 'dumps/ti59/TMC0571B.txt'],
                    ['dumps/ti59/TMC0582-CONST-K.txt', 'dumps/ti59/TMC0583-CONST-K.txt'])
    assert w[0] == 0x0A01 and w[6143] == 0x1987
    carr(out, 'ti59_rom', w, 'unsigned short', 16); carr(out, 'ti59_const', c)
    w, c = firmware(base, ['dumps/ti58c/CD2400.txt', 'dumps/ti58c/CD2401.txt', 'dumps/ti58c/TMC0573.txt'],
                    ['dumps/ti58c/CD2400-CONST-K.txt', 'dumps/ti58c/CD2401-CONST-K.txt'])
    carr(out, 'ti58c_rom', w, 'unsigned short', 16); carr(out, 'ti58c_const', c)
    mods = []
    order = ['ML', 'ST', 'RE', 'SY', 'NG', 'AV', 'EE', 'LE', 'BD', 'SA', 'AG', 'MU', 'SE', 'RP']
    files = sorted(os.listdir(os.path.join(base, 'modules')), key=lambda f: order.index(f[:2]) if f[:2] in order else 99)
    for f in files:
        if not f.endswith('.rom.yaml'): continue
        n, d, data = module(os.path.join(base, 'modules', f))
        carr(out, 'ti_mod_' + n, list(data)); mods.append((n, d))
    out.write('const int ti_nmod = %d;\n' % len(mods))
    out.write('const char *const ti_mod_id[] = { %s };\n' % ', '.join('"%s"' % n for n, _ in mods))
    out.write('const char *const ti_mod_name[] = { %s };\n' % ', '.join('"%s"' % d.replace('"', '') for _, d in mods))
    out.write('const unsigned char *const ti_mod_data[] = { %s };\n' % ', '.join('ti_mod_' + n for n, _ in mods))

if __name__ == '__main__':
    main()
