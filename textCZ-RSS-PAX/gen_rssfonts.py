#!/usr/bin/env python3
# gen_rssfonts.py - vygeneruje rssfonts.h: fonty pro RSS ctecku na PAXu
# Znaky ISO-8859-2 (32..255, cestina/polstina/slovenstina), 2 bity na pixel (4 urovne jasu),
# proporcionalni (DejaVu Sans) i pevna sirka (DejaVu Sans Mono), nekolik velikosti.
# Pouziti: python3 gen_rssfonts.py > rssfonts.h
from PIL import Image, ImageDraw, ImageFont

FAMILIES = [
    ("prop",  "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"),
    ("mono",  "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"),
]
SIZES = [10, 12, 14, 17]          # velikost pisma v px (em); vyska radku vyjde o neco vetsi

def render_font(path, size):
    f = ImageFont.truetype(path, size)
    asc, desc = f.getmetrics()
    h = asc + desc
    glyphs = []
    for code in range(32, 256):
        try:
            ch = bytes([code]).decode("iso-8859-2")
        except UnicodeDecodeError:
            ch = "?"
        if code < 0xA0 and code >= 0x7F:
            ch = " "
        adv = int(round(f.getlength(ch)))
        if adv < 1:
            adv = max(1, size // 3)
        w = adv
        img = Image.new("L", (w + 4, h), 0)
        d = ImageDraw.Draw(img)
        d.text((0, 0), ch, font=f, fill=255)
        # orez na sirku advance (nektere glyfy presahuji o 1 px - nechat, pokud se vejde)
        px = img.load()
        rows = []
        for y in range(h):
            row = []
            for x in range(w):
                v = px[x, y]
                row.append(0 if v < 40 else 1 if v < 120 else 2 if v < 200 else 3)
            rows.append(row)
        glyphs.append((w, rows))
    return h, asc, glyphs

def main():
    out = []
    out.append("// rssfonts.h - vygenerovano gen_rssfonts.py (DejaVu, ISO-8859-2, 2 bpp)")
    out.append("#ifndef RSSFONTS_H\n#define RSSFONTS_H\n#include <stdint.h>")
    out.append("typedef struct { uint8_t w; uint32_t off; } rf_glyph_t;          // off = index do bits (v bajtech)")
    out.append("typedef struct { const char *name; uint8_t h, asc, size; const rf_glyph_t *g; const uint8_t *bits; } rf_font_t;")
    names = []
    for fam, path in FAMILIES:
        for size in SIZES:
            h, asc, glyphs = render_font(path, size)
            nm = f"rf_{fam}{size}"
            bits = bytearray(); tab = []
            for w, rows in glyphs:
                tab.append((w, len(bits)))
                acc = 0; n = 0
                for row in rows:
                    for v in row:
                        acc |= v << (2 * n); n += 1
                        if n == 4:
                            bits.append(acc); acc = 0; n = 0
                if n:
                    bits.append(acc)
            out.append(f"static const uint8_t {nm}_bits[{len(bits)}] = {{")
            for i in range(0, len(bits), 24):
                out.append("  " + ",".join(str(b) for b in bits[i:i + 24]) + ",")
            out.append("};")
            out.append(f"static const rf_glyph_t {nm}_g[224] = {{")
            for i in range(0, len(tab), 8):
                out.append("  " + ",".join(f"{{{w},{o}}}" for w, o in tab[i:i + 8]) + ",")
            out.append("};")
            names.append((nm, fam, size, h, asc))
    out.append(f"#define RF_NSIZES {len(SIZES)}")
    out.append("static const rf_font_t RF_FONTS[2][RF_NSIZES] = {")
    for fi, (fam, _) in enumerate(FAMILIES):
        row = []
        for nm, f2, size, h, asc in names:
            if f2 == fam:
                row.append(f'{{"{fam} {size}", {h}, {asc}, {size}, {nm}_g, {nm}_bits}}')
        out.append("  { " + ", ".join(row) + " },")
    out.append("};\n#endif")
    print("\n".join(out))

main()
