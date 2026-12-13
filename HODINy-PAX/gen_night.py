#!/usr/bin/env python3
# gen_night.py – nocni hodiny: cerne pozadi, tlumene svetle indexy, ciselne 12/3/6/9,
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
# obdelnikovy "cifernik" (jako nocni hodiny na fotce): indexy miri do stredu
# a konci na okraji zaobleneho obdelniku
HA, HB, RC = 115.0, 119.0, 16.0          # polosirka, polovyska, polomer rohu


def sdf(x, y):
    qx, qy = abs(x) - (HA - RC), abs(y) - (HB - RC)
    return math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0) - RC


def edge(a_deg):
    """vzdalenost od stredu k okraji obdelniku ve smeru a (po smeru hodin od 12)"""
    a = math.radians(a_deg)
    ux, uy = math.sin(a), -math.cos(a)
    lo, hi = 0.0, 200.0
    for _ in range(40):
        m = (lo + hi) / 2
        lo, hi = (m, hi) if sdf(ux * m, uy * m) < 0 else (lo, m)
    return lo


def tick(a, r0, r1, w, col):
    along, across = radial((CX, CY), a)
    comp(col, smooth(w, np.abs(across)) * smooth(r1, along) * smooth(-r0, -along))


for m in range(60):
    a = m * 6.0
    d = edge(a) - 2.0
    if m % 5 == 0:
        if m % 15 == 0:
            tick(a, d - 9.0, d, 1.35, IDX)                 # kratka carka nad cislici
        else:
            tick(a, d - 26.0, d, 1.35, IDX)                # dlouhy hodinovy index
    else:
        tick(a, d - 5.0, d, 0.45, MIN)

for h, txt in ((0, "12"), (3, "3"), (6, "6"), (9, "9")):
    a = h * 30.0
    x, y = K.pt((CX, CY), edge(a) - 28.0, a)
    put_text(txt, FONT_L, 27.0, x, y, IDX)

DAYS = ["NE", "PO", "ÚT", "ST", "ČT", "PÁ", "SO"]
g_day = [K.glyph(d, FONT_R, 12.0, 0.6) for d in DAYS]
g_date = [K.glyph(str(d), FONT_R, 12.0) for d in range(1, 32)]
g_pct = [K.glyph(f"{p}%", FONT_R, 11.0) for p in range(0, 101)]
q = K.q8
defines = [("CLK_X", q(CX)), ("CLK_Y", q(CY)),
           ("DAY_X", int(round(CX + 42))), ("DATE_X", int(round(CX + 62))),
           ("BAT_X", int(round(CX - 52))), ("WIN_Y", int(round(CY)))]
K.write_header("dial_night.h", "night", defines,
               {"day": g_day, "date": g_date, "pct": g_pct}, "dial_night_preview.png")
