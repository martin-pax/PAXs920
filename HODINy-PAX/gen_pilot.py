#!/usr/bin/env python3
# gen_pilot.py – pilotni chronograf (ocelove pouzdro, otocna luneta, 3 subdialy,
# okenko den+datum, krémove arabske cislice, ocelovy naramek).
#   python3 gen_pilot.py black   -> dial_pilot.h      (cerny cifernik)
#   python3 gen_pilot.py blue    -> dial_pilotb.h     (modry cifernik)
# Za behu (hodiny.c): ruciky, ruciky subdialu, text v okenku den/datum.
# Subdialy: nahore 24 h, vlevo baterie (0-100 %), dole mesic (12/3/6/9).
import sys, math
import numpy as np
import dialkit as K
from dialkit import X, Y, CX, CY, comp, polar, radial, angle, smooth, pt, metal, put_text, rrect

variant = sys.argv[1] if len(sys.argv) > 1 else "black"
if variant == "blue":
    PREFIX, OUT = "pilotb", "dial_pilotb.h"
    DIAL = np.array([22.0, 52.0, 120.0])           # modra se "slunecnim" leskem
    SUBC = np.array([18.0, 42.0, 100.0])
else:
    PREFIX, OUT = "pilot", "dial_pilot.h"
    DIAL = np.array([16.0, 16.0, 18.0])
    SUBC = np.array([12.0, 12.0, 14.0])

STEEL = (196, 200, 206)
CREAM = (238, 222, 190)
WHITE = (236, 236, 236)
R_CASE, R_BZO, R_BZI, R_DIAL = 101.0, 99.0, 88.0, 84.0
SUB_R = 18.5
SUBT, SUBL, SUBB = (CX, CY - 33.0), (CX - 33.0, CY), (CX, CY + 33.0)
WIN = (CX + 31.0, CY)                       # stred okenka den+datum
WIN_DAY = (WIN[0] - 6.5, CY)                # stred textu dne
WIN_DATE = (WIN[0] + 12.0, CY)              # stred cisla dne
BRW = 41.0                                  # polovina sirky naramku

rng = np.random.default_rng(3)
dx, dy, r = polar((CX, CY))
ang = angle((CX, CY))
cs, sn = dx / np.maximum(r, 1e-6), dy / np.maximum(r, 1e-6)

# ---------------------------------------------------------------- 1) naramek
outside = np.abs(Y - CY) > R_CASE - 25
br = (np.abs(X - CX) < BRW) & outside
yy = np.abs(Y - CY)
LINK = 15.0
lpos = ((yy - R_CASE) % LINK) / LINK                       # 0..1 v clanku
cen = np.abs(X - CX) < BRW * 0.36
brush = 1 + (rng.random(X.shape) - 0.5) * 0.06             # podelne kartacovani
brush = np.repeat(brush[:, :1], X.shape[1], axis=1) * 0.5 + brush * 0.5
# kazdy clanek: vypoukly napric (osa x), mezery mezi clanky tmave
# kartacovana ocel: kazdy dil clanku vypoukly napric, mezery tmave, u pouzdra stin
t = np.where(cen, (X - CX) / (BRW * 0.36),
             ((np.abs(X - CX) - BRW * 0.36) / (BRW * 0.64) * 2 - 1))
streak = 1 + (rng.random(X.shape[1]) - 0.5)[None, :] * 0.10          # podelne ryhy
shade = np.where(cen, 1.00 - 0.22 * t * t, 0.86 - 0.30 * t * t) * streak
shade = shade * (1 - 0.10 * np.cos(lpos * math.pi * 2) * 0.5)
shade = shade * (0.80 + 0.20 * np.clip((yy - R_CASE) / 40.0, 0, 1))   # u pouzdra tmavsi
col = K.flat_metal((214, 217, 222), shade)
gap = (np.abs(lpos - 0.5) > 0.465) | (np.abs(np.abs(X - CX) - BRW * 0.36) < 0.55)
col = np.where(gap[..., None], col * 0.42, col)
edge = np.clip(1 - np.abs(np.abs(X - CX) - BRW) / 1.2, 0, 1)
comp(col, br.astype(float))
comp((90, 92, 98), edge * outside * 0.8)

# ---------------------------------------------------------------- 2) stin, usi
body = (r < R_CASE + 6).astype(float)
body = np.maximum(body, ((np.abs(X - CX) < BRW + 6) & (yy < R_CASE + 18)).astype(float))
K.shadow(body)
ax = np.abs(X - CX)
lug = (ax > BRW - 7) & (ax < BRW + 6) & (yy > 40) & (yy < R_CASE + 14) & (r > R_CASE - 8)
tl = np.clip((ax - (BRW - 7)) / 13.0, 0, 1)                 # 0 vnitrni .. 1 vnejsi hrana
lsh = (0.95 - 0.45 * tl ** 2) * (0.85 + 0.15 * np.clip((yy - R_CASE + 8) / 20.0, 0, 1))
comp(K.flat_metal((214, 217, 222), lsh), lug.astype(float))

# ---------------------------------------------------------------- 3) tlacitka + korunka
for a in (55, 125):
    al, ac = radial((CX, CY), a)
    tt = np.clip(ac / 4.8, -1, 1)
    ar = math.radians(a)
    nz = np.sqrt(np.clip(1 - tt * tt, 0.05, 1))
    col = metal(-tt * math.cos(ar) * 0.9, -tt * math.sin(ar) * 0.9, nz, STEEL)
    comp(col * 0.9, ((al > R_CASE - 4) & (al < R_CASE + 6) & (np.abs(ac) < 3.4)).astype(float))   # driek
    comp(col, ((al > R_CASE + 5) & (al < R_CASE + 13) & (np.abs(ac) < 4.8)).astype(float))       # hlava
    comp((70, 72, 78), np.exp(-((al - R_CASE - 13) / 0.5) ** 2) * (np.abs(ac) < 4.8))
al, ac = radial((CX, CY), 90)
tt = np.clip(ac / 7.0, -1, 1)
knurl = 0.75 + 0.25 * np.cos(ac * 2 * math.pi / 1.6)
col = metal(np.zeros_like(tt) + 0.2, tt, np.sqrt(np.clip(1 - tt * tt, 0.05, 1)), STEEL) * knurl[..., None]
comp(col, ((al > R_CASE - 3) & (al < R_CASE + 11) & (np.abs(ac) < 7.0)).astype(float))

# ---------------------------------------------------------------- 4) pouzdro + luneta s vroubky
q = np.clip((r - R_BZO) / (R_CASE - R_BZO), 0, 1)
nr = q * 0.9
comp(metal(nr * cs, nr * sn, np.sqrt(1 - nr * nr), STEEL), smooth(R_CASE, r))
# vroubky po obvodu lunety (60 zubu), zuby tmavsi v mezerach
tooth = 0.5 + 0.5 * np.cos(np.radians(ang) * 60)
rim = smooth(R_BZO + 1.2, r) * (1 - smooth(R_BZO - 3.5, r))
nt = 0.6 * (tooth - 0.5)
tcol = metal(nr * cs - nt * sn, nr * sn + nt * cs, np.ones_like(r) * 0.8, STEEL)
tcol = tcol * (0.55 + 0.45 * tooth)[..., None]
comp(tcol, rim * smooth(R_BZO + 0.4 + 1.2 * tooth, r, 0.5) * (r > R_BZO - 3.5))
# horni plocha lunety – kartacovana ocel, mirne kuzelova
bsh = 0.80 + 0.18 * np.cos(np.radians(ang) * 2 - 0.9) + (rng.random(r.shape) - 0.5) * 0.04
bez = K.flat_metal((212, 214, 220), bsh)
comp(bez, smooth(R_BZO - 3.2, r) * (1 - smooth(R_BZI, r)))
comp((60, 62, 66), np.exp(-((r - R_BZO + 3.3) / 0.4) ** 2) * 0.7)
INKB = (24, 24, 28)
for h in range(12):
    a = h * 30
    rr = (R_BZI + R_BZO - 3.2) / 2
    if h == 0:
        tri_al, tri_ac = radial((CX, CY), 0)
        tri = (tri_al > rr - 4) & (tri_al < rr + 3.5) & (np.abs(tri_ac) < (tri_al - (rr - 4)) * 0.6)
        comp(INKB, tri.astype(float))
    elif h % 2 == 0:
        x, y = pt((CX, CY), rr, a)
        put_text(str(h), K.FONT_SANS, 7.0, x, y, INKB, rot=a if 90 < a < 270 and False else a)
    else:
        al_, ac_ = radial((CX, CY), a)
        comp(INKB, ((al_ > rr - 3) & (al_ < rr + 3)).astype(float) * smooth(0.5, np.abs(ac_), 0.3))
# sklo/rehaut: tenky tmavy prstenec mezi lunetou a cifernikem
comp((30, 30, 34), smooth(R_BZI, r) * (1 - smooth(R_DIAL, r)))
comp((150, 150, 156), np.exp(-((r - R_BZI + 0.5) / 0.5) ** 2) * 0.6)

# ---------------------------------------------------------------- 5) cifernik
sun = 1 + 0.09 * np.cos(np.radians(ang) * 2 - 1.2) + 0.05 * np.cos(np.radians(ang) * 6)   # slunecni paprsky
vig = 1.05 - 0.15 * (r / R_DIAL) ** 2
dial = DIAL[None, None, :] * (sun * vig)[..., None]
shd = 0.35 * np.clip(np.cos(np.arctan2(dy, dx) - K.TH_L), 0, 1) * np.exp(-(R_DIAL - r) / 2.5)
dial *= (1 - shd)[..., None]
comp(dial, smooth(R_DIAL, r))

# minutova draha: jemne rysky 1/5 s mezi R_T0..R_T1, pak trojuhelniky a mala cisla
R_T1, R_T0 = R_DIAL - 1.0, R_DIAL - 5.5
comp(WHITE, np.exp(-((r - R_T0) / 0.3) ** 2) * 0.8)
for i in range(300):
    al_, ac_ = radial((CX, CY), i * 1.2)
    big = i % 5 == 0
    comp(WHITE, ((al_ > R_T0 + (0 if big else 1.8)) & (al_ < R_T1)).astype(float) *
         smooth(0.32 if big else 0.16, np.abs(ac_), 0.25) * (1.0 if big else 0.75))
for m in range(12):
    a = m * 30
    al_, ac_ = radial((CX, CY), a)
    tri = (al_ > R_T0 - 5.5) & (al_ < R_T0 - 0.8) & (np.abs(ac_) < (al_ - (R_T0 - 5.5)) * 0.42)
    comp(CREAM, tri.astype(float))
    lab = "60" if m == 0 else str(m * 5)
    if m in (3, 9):
        continue
    x, y = pt((CX, CY), R_T0 - 10.5, a + (8 if m not in (0, 6) else 0))
    if m == 6:
        continue
    put_text(lab, K.FONT_SANS, 5.2, x, y, WHITE)
# "SWISS 30 MADE" u sesky
put_text("30", K.FONT_SANS, 5.2, CX, CY + R_T0 - 10.5, WHITE)
put_text("SWISS", K.FONT_SANS, 3.6, CX - 15, CY + R_T0 - 10.5, WHITE, spacing=0.3)
put_text("MADE", K.FONT_SANS, 3.6, CX + 15, CY + R_T0 - 10.5, WHITE, spacing=0.3)

# velke arabske cislice (lume) + obdelniky na 3, 6, 9
R_NUM = 60.0
for h in (1, 2, 4, 5, 7, 8, 10, 11):
    x, y = pt((CX, CY), R_NUM, h * 30)
    m = K.text_mask(str(h), K.FONT_COND_B, 19.5, x, y)
    sh = np.roll(np.roll(m, int(0.8 * K.S), 0), int(0.5 * K.S), 1)
    comp((0, 0, 0), sh * 0.5)
    comp(CREAM, m)
for a in (90, 270, 180):
    al_, ac_ = radial((CX, CY), a)
    rr = R_T0 - 9.5 if a != 180 else R_T0 - 16
    comp(CREAM, ((al_ > rr - 3.2) & (al_ < rr + 3.2) & (np.abs(ac_) < 1.6)).astype(float))
al_, ac_ = radial((CX, CY), 180)

# ---------------------------------------------------------------- 6) subdialy
def subdial(c):
    sdx, sdy, sr = polar(c)
    az = 1 + 0.06 * np.sin(sr * 2 * math.pi / 1.3)      # kruhove "azurage"
    colr = SUBC[None, None, :] * az[..., None]
    shd_ = 0.4 * np.clip(np.cos(np.arctan2(sdy, sdx) - K.TH_L), 0, 1) * np.exp(-(SUB_R - sr) / 1.5)
    hil = 0.25 * np.clip(-np.cos(np.arctan2(sdy, sdx) - K.TH_L), 0, 1) * np.exp(-(SUB_R - sr) / 0.7)
    comp(colr * (1 - shd_ + hil)[..., None], smooth(SUB_R, sr))
    comp((170, 172, 178), np.exp(-((sr - SUB_R) / 0.45) ** 2))
    return sdx, sdy, sr

def sub_ticks(c, n, major_every, r0, r1, wmaj=0.4, wmin=0.22):
    for i in range(n):
        al_, ac_ = radial(c, i * 360.0 / n)
        mj = i % major_every == 0
        comp(WHITE, ((al_ > (r0 if mj else r0 + 1.2)) & (al_ < r1)).astype(float) *
             smooth(wmaj if mj else wmin, np.abs(ac_), 0.25))

def sub_label(c, rr, a, t, size=5.4):
    x, y = pt(c, rr, a)
    put_text(t, K.FONT_SANS, size, x, y, WHITE)

# nahore: 24 h (sedy prstenec jako na predloze)
sdx, sdy, sr = subdial(SUBT)
comp((70, 72, 78) if variant != "blue" else (120, 140, 175), ((sr > SUB_R - 3.2) & (sr < SUB_R - 0.6)).astype(float))
sub_ticks(SUBT, 48, 12, SUB_R - 3.2, SUB_R - 0.6)
for a in (90, 180, 270):
    al_, ac_ = radial(SUBT, a)
    comp(WHITE, ((al_ > SUB_R - 9) & (al_ < SUB_R - 5)).astype(float) * smooth(0.7, np.abs(ac_), 0.3))
sub_label(SUBT, SUB_R - 8.0, 0, "24")

# vlevo: baterie 0..100 % (225° -> 135° pres 12)
subdial(SUBL)
for i in range(11):
    a = 225 + i * 27
    al_, ac_ = radial(SUBL, a)
    mj = i % 5 == 0
    comp(WHITE, ((al_ > SUB_R - (3.6 if mj else 2.4)) & (al_ < SUB_R - 0.6)).astype(float) *
         smooth(0.42 if mj else 0.24, np.abs(ac_), 0.25))
sub_label(SUBL, SUB_R - 8.5, 232, "0")
sub_label(SUBL, SUB_R - 8.0, 0, "50")
sub_label(SUBL, SUB_R - 9.0, 128, "100", 4.6)
put_text("%", K.FONT_SANS_B, 4.6, SUBL[0], SUBL[1] + 10.5, WHITE)

# dole: mesic 1..12
subdial(SUBB)
sub_ticks(SUBB, 12, 3, SUB_R - 3.4, SUB_R - 0.6)
for a, t in ((0, "12"), (90, "3"), (180, "6"), (270, "9")):
    sub_label(SUBB, SUB_R - 8.0, a, t)

# ---------------------------------------------------------------- 7) okenko den + datum
frame, _ = rrect(WIN[0], WIN[1], 36.0, 13.0, 1.6)
comp((200, 202, 208), frame)
w1, _ = rrect(WIN_DAY[0], CY, 21.0, 10.0, 0.8)
w2, _ = rrect(WIN_DATE[0], CY, 11.5, 10.0, 0.8)
comp((14, 14, 16), w1)
comp((14, 14, 16), w2)
comp((0, 0, 0), np.clip(w1 + w2, 0, 1) * np.exp(-(Y - (CY - 5)) / 1.2) * 0.6)   # stin horni hrany
put_text("PAX", K.FONT_SANS_B, 7.4, WIN[0], CY - 13.5, WHITE, spacing=0.8)
put_text("CHRONOMETER", K.FONT_SANS_B, 4.3, WIN[0], CY + 13.0, WHITE, spacing=0.15)

# ---------------------------------------------------------------- 8) odlesk skla
glint = np.exp(-((dx * 0.7 + dy * 0.7 + 35) / 18.0) ** 2) * smooth(R_BZI, r) * 0.06
comp((255, 255, 255), glint)

# ---------------------------------------------------------------- vystup
days = ["SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"]
g_day = [K.glyph(d, K.FONT_COND_B, 8.0, spacing=0.2) for d in days]
g_date = [K.glyph(str(d), K.FONT_COND_B, 8.0) for d in range(1, 32)]
q = K.q8
defines = [("CLK_X", q(CX)), ("CLK_Y", q(CY)),
           ("SUBT_X", q(SUBT[0])), ("SUBT_Y", q(SUBT[1])),
           ("SUBL_X", q(SUBL[0])), ("SUBL_Y", q(SUBL[1])),
           ("SUBB_X", q(SUBB[0])), ("SUBB_Y", q(SUBB[1])),
           ("DAY_X", int(round(WIN_DAY[0]))), ("DATE_X", int(round(WIN_DATE[0]))), ("WIN_Y", int(round(CY))),
           ("SUB_LEN", int(SUB_R - 3))]
K.write_header(OUT, PREFIX, defines, {"day": g_day, "date": g_date}, OUT.replace(".h", "_preview.png"))
