#!/usr/bin/env python3
# gen_night_round.py – nocni hodiny (kulate): cerne pozadi, tlumene svetle indexy, ciselne 12/3/6/9,
# vlevo baterie, vpravo den + datum (cervene). python3 gen_night.py -> dial_night.h
# Za behu (hodiny.c): tenke svetle ruciky, cervena vterinovka, texty z glyfu.
import math
import numpy as np
import dialkit as K
from dialkit import X, Y, CX, CY, comp, polar, radial, smooth, put_text

FONT_L = "/usr/share/fonts/truetype/roboto/hinted/Roboto-Light.ttf"
FONT_R = "/usr/share/fonts/truetype/roboto/hinted/Roboto-Regular.ttf"
IDX = (176, 176, 180)          # tlumena bila (v noci neoslnuje)
MIN = (110, 110, 114)
R_OUT = 108.0

K.img[:] = 0.0
dx, dy, r = polar((CX, CY))

for m in range(60):
    a = m * 6.0
    along, across = radial((CX, CY), a)
    if m % 5 == 0:
        h = m // 5
        if h in (0, 3, 6, 9):
            continue
        inner, w, col = R_OUT - 22.0, 1.25, IDX
    else:
        inner, w, col = R_OUT - 5.0, 0.45, MIN
    mask = smooth(w, np.abs(across)) * smooth(R_OUT, along) * smooth(-inner, -along)
    comp(col, mask)

for h, txt in ((0, "12"), (3, "3"), (6, "6"), (9, "9")):
    x, y = K.pt((CX, CY), R_OUT - 15.0, h * 30.0)
    put_text(txt, FONT_L, 27.0, x, y, IDX)

DAYS = ["NE", "PO", "ÚT", "ST", "ČT", "PÁ", "SO"]
g_day = [K.glyph(d, FONT_R, 12.0, 0.6) for d in DAYS]
g_date = [K.glyph(str(d), FONT_R, 12.0) for d in range(1, 32)]
g_pct = [K.glyph(f"{p}%", FONT_R, 11.0) for p in range(0, 101)]
q = K.q8
defines = [("CLK_X", q(CX)), ("CLK_Y", q(CY)),
           ("DAY_X", int(round(CX + 42))), ("DATE_X", int(round(CX + 62))),
           ("BAT_X", int(round(CX - 52))), ("WIN_Y", int(round(CY)))]
K.write_header("dial_nightr.h", "nightr", defines,
               {"day": g_day, "date": g_date, "pct": g_pct}, "dial_nightr_preview.png")
