#!/usr/bin/env python3
# gen_pmi.py - predrenderovany vzhled PMI-80 pro PAX (240x320 na vysku) -> pmi_skin.h
# Vzhled podle originalu (TESLA PMI-80): olivove pouzdro, tmavy LED displej nahore,
# membranova klavesnice 5x5 (modre funkcni, sede cislice), registry DE/SP/HL/AF/BC.
# Geometrie tlacitek se exportuje do .h a sdili s runtime (dotyk + kresleni cislic).
import numpy as np
from PIL import Image, ImageDraw, ImageFont

import sys
THEMES = {
 "olive": dict(bez=(116,122,92), bezln=(90,95,70), disp=(24,10,10), dispin=(12,4,4), dispb=(70,74,58),
               blue=(54,118,196), blued=(40,92,160), grey=(60,62,66), greyd=(44,46,50),
               txt=(240,240,245), reg=(200,200,180), title=(60,70,90), ink=(60,70,90)),
 "ferat": dict(bez=(28,10,12), bezln=(70,12,16), disp=(14,0,0), dispin=(6,0,0), dispb=(120,20,22),
               blue=(170,26,30), blued=(110,14,18), grey=(52,22,24), greyd=(36,14,16),
               txt=(245,220,220), reg=(190,120,120), title=(210,40,44), ink=(210,40,44)),
 "blue": dict(bez=(116,178,226), bezln=(70,120,165), disp=(24,10,10), dispin=(12,4,4), dispb=(70,110,150),
               blue=(54,118,196), blued=(40,92,160), grey=(60,62,66), greyd=(44,46,50),
               txt=(240,240,245), reg=(40,60,90), title=(30,50,110), ink=(30,50,110)),
}
TH = THEMES.get(sys.argv[1] if len(sys.argv)>1 else "olive", THEMES["olive"])
W, H = 240, 320
S = 3                              # supersampling
FB = "/usr/share/fonts/truetype/dejavu/"
def font(name, sz): return ImageFont.truetype(FB + name, sz)

im = Image.new("RGB", (W*S, H*S), TH["bez"])
d = ImageDraw.Draw(im)

def rrect(x, y, w, h, r, fill, outline=None, ow=0):
    d.rounded_rectangle([x*S, y*S, (x+w)*S-1, (y+h)*S-1], radius=r*S, fill=fill, outline=outline, width=ow*S)

# --- pouzdro: jemny ramecek
d.rectangle([2*S,2*S,(W-2)*S,(H-2)*S], outline=TH["bezln"], width=2*S)

# --- horni popis: logo TESLA + PMI-80
INK = TH["ink"]
try:
    logo = Image.open("tesla_logo.png").convert("L").resize((26*S,26*S), Image.LANCZOS)
    import numpy as _np
    lum = _np.asarray(logo, _np.float32)
    alpha = _np.clip((235.0 - lum) / 150.0, 0, 1)   # bile pozadi -> pruhledne, modre cary -> plne
    a = Image.fromarray((alpha*255).astype('uint8'))
    solid = Image.new("RGBA", logo.size, INK + (255,))
    im.paste(solid, (11*S, 8*S), a)             # obarvi logo na INK, pozadi prosvita pouzdro
except Exception as e:
    d.ellipse([11*S,8*S,37*S,34*S], outline=INK, width=2*S)
d.text((150*S,11*S), "PMI-80", font=font("DejaVuSans-Bold.ttf",18*S), fill=TH["title"])

# --- LED displej (tmavy panel)
DX, DY, DW, DH = 10, 34, 220, 64
rrect(DX, DY, DW, DH, 7, TH["disp"], outline=TH["dispb"], ow=2)
rrect(DX+5, DY+5, DW-10, DH-10, 4, TH["dispin"])

# --- klavesnice 5x5: geometrie
KX0, KY0 = 14, 112            # levy horni roh prvniho tlacitka
BW, BH = 40, 34               # rozmer tlacitka
GX, GY = 4, 7                 # mezery
KPX, KPY = BW+GX, BH+GY       # rozteč

BLUE = TH["blue"]; BLUED = TH["blued"]
GREY = TH["grey"]; GREYD = TH["greyd"]
LABELS = [
    ["RE","I","EX","R","BR"],
    ["C","D","E","F","M"],
    ["8","9","A","B","L"],
    ["4","5","6","7","S"],
    ["0","1","2","3","="],
]
BLUEKEYS = {"RE","I","EX","R","BR","M","L","S","="}
REG = {(1,1):"DE",(2,0):"SP",(2,1):"HL",(2,2):"AF",(2,3):"BC"}
fB = font("DejaVuSans-Bold.ttf", 16*S)
fR = font("DejaVuSans.ttf", 8*S)
for r in range(5):
    for c in range(5):
        x = KX0 + c*KPX; y = KY0 + r*KPY
        name = LABELS[r][c]
        blue = name in BLUEKEYS
        rrect(x, y, BW, BH, 6, BLUED if blue else GREYD)          # stin
        rrect(x, y, BW, BH-2, 6, BLUE if blue else GREY, outline=(30,32,36), ow=1)
        tb = d.textbbox((0,0), name, font=fB)
        d.text((x*S + (BW*S-(tb[2]-tb[0]))//2, y*S + (BH*S-(tb[3]-tb[1]))//2 - tb[1] - 2*S), name, font=fB, fill=TH["txt"])
        reg = REG.get((r,c))
        if reg:
            rb = d.textbbox((0,0), reg, font=fR)
            d.text((x*S + (BW*S-(rb[2]-rb[0]))//2, (y-9)*S), reg, font=fR, fill=TH["reg"])

small = im.resize((W, H), Image.LANCZOS)
if len(sys.argv)>2:
    small.convert("RGB").save(sys.argv[2])     # 24bit BMP skin
    print("ok BMP", sys.argv[2]); sys.exit(0)
small.save("pmi_skin_preview.png")
a = np.asarray(small, np.uint16)
r5 = (a[:,:,0] >> 3) & 0x1F; g6 = (a[:,:,1] >> 2) & 0x3F; b5 = (a[:,:,2] >> 3) & 0x1F
px = (r5 << 11) | (g6 << 5) | b5
with open("pmi_skin.h","w") as f:
    f.write("// vygenerovano gen_pmi.py - needitovat rucne\n#ifndef PMI_SKIN_H\n#define PMI_SKIN_H\n")
    f.write("#include <stdint.h>\n")
    f.write(f"#define PMI_W {W}\n#define PMI_H {H}\n")
    f.write(f"#define PMI_DX {DX}\n#define PMI_DY {DY}\n#define PMI_DW {DW}\n#define PMI_DH {DH}\n")
    f.write(f"#define PMI_KX0 {KX0}\n#define PMI_KY0 {KY0}\n#define PMI_BW {BW}\n#define PMI_BH {BH}\n#define PMI_KPX {KPX}\n#define PMI_KPY {KPY}\n")
    f.write(f"static const uint16_t pmi_skin[{H}*{W}] = {{\n")
    flat = px.flatten()
    for i in range(0, len(flat), 16):
        f.write(",".join("0x%04X"%v for v in flat[i:i+16]) + ",\n")
    f.write("};\n#endif\n")
print("ok pmi_skin.h", small.size)
