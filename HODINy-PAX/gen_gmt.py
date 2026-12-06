#!/usr/bin/env python3
# gen_gmt.py – GMT hodinky: zlate pouzdro a petidilny "jubilee" naramek, dvoubarevna
# 24hodinova luneta (cerna/seda keramika), cerny cifernik s lume body, datum s lupou.
#   python3 gen_gmt.py -> dial_gmt.h
# Za behu (hodiny.c): ruciky (hod. "Mercedes", min., vter., GMT = UTC na luneta) a cislo dne.
import math
import numpy as np
import dialkit as K
from dialkit import X, Y, CX, CY, comp, polar, radial, angle, smooth, pt, metal, put_text, rrect

GOLD = (222, 180, 92)
GOLD_TXT = (214, 178, 108)
LUME = (238, 238, 228)
R_CASE, R_COIN, R_INS_O, R_INS_I, R_FL, R_DIAL = 100.0, 97.0, 92.0, 70.0, 66.0, 62.0
BRW = 37.0
DATE = (CX + 44.0, CY)        # okenko data (stred)

rng = np.random.default_rng(5)
dx, dy, r = polar((CX, CY))
ang = angle((CX, CY))
cs, sn = dx / np.maximum(r, 1e-6), dy / np.maximum(r, 1e-6)
yy = np.abs(Y - CY)
ax = np.abs(X - CX)

# ---------------------------------------------------------------- 1) jubilee naramek
outside = yy > R_CASE - 25
br = (ax < BRW) & outside
LINK = 11.0
lpos = ((yy - R_CASE) % LINK) / LINK
# 5 dilu napric: velke krajni (lestene/kartacovane), 3 male prostredni (lestene, posunute o pul)
OUT_W = BRW * 0.42                      # sirka krajniho dilu
inner = ax < BRW - OUT_W
pos_in = (X - CX + (BRW - OUT_W)) / (2 * (BRW - OUT_W)) * 3      # 0..3 pres 3 male dily
part = np.floor(pos_in)
lp2 = np.where(inner & (part == 1), ((yy - R_CASE + LINK / 2) % LINK) / LINK, lpos)   # stredni posunuty
tx = np.where(inner, (pos_in % 1.0) * 2 - 1, ((ax - (BRW - OUT_W)) / OUT_W) * 2 - 1)
ty = lp2 * 2 - 1
# male dily: lestene "polstarky" (svetlejsi, odlesk uprostred), krajni: kartacovane
streak = 1 + (rng.random(X.shape[1]) - 0.5)[None, :] * 0.08
sh_in = 1.02 - 0.30 * tx * tx - 0.25 * ty * ty + 0.35 * np.exp(-(tx * tx + (ty + 0.3) ** 2) / 0.12)
sh_out = (0.88 - 0.30 * tx * tx) * streak
shade = np.where(inner, sh_in, sh_out)
col = K.flat_metal(GOLD, shade)
gap = np.where(inner, np.abs(lp2 - 0.5) > 0.42, np.abs(lpos - 0.5) > 0.46)
gap = gap | ((np.abs(pos_in % 1.0 - 0.5) > 0.45) & inner) | (np.abs(ax - (BRW - OUT_W)) < 0.6)
col = np.where(gap[..., None], col * 0.38, col)
col = col * (0.80 + 0.20 * np.clip((yy - R_CASE) / 40.0, 0, 1))[..., None]
comp(col, br.astype(float))

# ---------------------------------------------------------------- 2) stin, usi, korunka
body = (r < R_CASE + 6).astype(float)
body = np.maximum(body, ((ax < BRW + 8) & (yy < R_CASE + 16)).astype(float))
K.shadow(body)
lug = (ax > BRW - 8) & (ax < BRW + 8) & (yy > 40) & (yy < R_CASE + 12) & (r > R_CASE - 8)
tl = np.clip((ax - (BRW - 8)) / 16.0, 0, 1)
lsh = (0.95 - 0.40 * tl ** 2) * (0.85 + 0.15 * np.clip((yy - R_CASE + 8) / 20.0, 0, 1))
comp(K.flat_metal(GOLD, lsh * 1.05), lug.astype(float))
# ochrana korunky + korunka (zlato, vroubky)
al, ac = radial((CX, CY), 90)
guard = (al > R_CASE - 6) & (al < R_CASE + 4) & (np.abs(ac) < 13) & (np.abs(ac) > 6.5)
comp(K.flat_metal(GOLD, 0.95 - 0.3 * np.clip((al - R_CASE + 6) / 10, 0, 1)), guard.astype(float))
tt = np.clip(ac / 6.5, -1, 1)
knurl = 0.72 + 0.28 * np.cos(ac * 2 * math.pi / 1.5)
ccol = metal(np.zeros_like(tt) + 0.2, tt, np.sqrt(np.clip(1 - tt * tt, 0.05, 1)), GOLD) * knurl[..., None]
comp(ccol, ((al > R_CASE - 4) & (al < R_CASE + 10) & (np.abs(ac) < 6.5)).astype(float))

# ---------------------------------------------------------------- 3) pouzdro + vroubkovany okraj lunety
q = np.clip((r - R_COIN) / (R_CASE - R_COIN), 0, 1)
nr = q * 0.9
comp(metal(nr * cs, nr * sn, np.sqrt(1 - nr * nr), GOLD), smooth(R_CASE, r))
tooth = 0.5 + 0.5 * np.cos(np.radians(ang) * 120)
nt = 0.55 * (tooth - 0.5)
coin = metal(-0.35 * cs - nt * sn, -0.35 * sn + nt * cs, np.ones_like(r) * 0.85, GOLD) * (0.62 + 0.38 * tooth)[..., None]
comp(coin, smooth(R_COIN + 0.6 * tooth, r, 0.5) * (1 - smooth(R_INS_O, r)))

# ---------------------------------------------------------------- 4) keramicka vlozka 24 h
top = (ang > 270) | (ang < 90)                 # 18 -> 24 -> 6 cerna, zbytek seda
ins = np.where(top[..., None], np.array([18.0, 18, 20])[None, None, :], np.array([92.0, 94, 98])[None, None, :])
# plynuly prechod na 6 a 18 h
blend = np.clip((np.abs(((ang - 90 + 180) % 360) - 180)) / 1.2, 0, 1) * np.clip((np.abs(((ang - 270 + 180) % 360) - 180)) / 1.2, 0, 1)
gl = 1 + 0.10 * np.cos(np.radians(ang) - 2.4) - 0.08 * ((r - R_INS_I) / (R_INS_O - R_INS_I) - 0.5)
ins = ins * gl[..., None]
comp(ins, smooth(R_INS_O, r) * (1 - smooth(R_INS_I, r)))
comp((0, 0, 0), np.exp(-((r - R_INS_O) / 0.5) ** 2) * 0.5)
R_B = (R_INS_O + R_INS_I) / 2
for h in range(24):
    a = h * 15
    if h == 0:
        al_, ac_ = radial((CX, CY), 0)
        tri = (al_ > R_B - 5.5) & (al_ < R_B + 5.5) & (np.abs(ac_) < (R_B + 5.5 - al_) * 0.62)
        comp(GOLD_TXT, tri.astype(float))
    elif h % 2 == 0:
        x, y = pt((CX, CY), R_B, a)
        put_text(str(h), K.FONT_SANS_B, 10.0, x, y, GOLD_TXT, rot=a)
    else:
        x, y = pt((CX, CY), R_B, a)
        sdx, sdy, sr = polar((x, y))
        comp(GOLD_TXT, smooth(1.3, sr, 0.4))

# ---------------------------------------------------------------- 5) rehaut (vnitrni prstenec s ryskami)
comp((40, 40, 44), smooth(R_INS_I, r) * (1 - smooth(R_FL, r)))
comp((150, 140, 110), np.exp(-((r - R_INS_I + 0.4) / 0.5) ** 2) * 0.8)
for i in range(60):
    al_, ac_ = radial((CX, CY), i * 6)
    comp((190, 190, 190), ((al_ > R_FL + 0.6) & (al_ < R_INS_I - 1.2)).astype(float) * smooth(0.22, np.abs(ac_), 0.25) * 0.8)

# ---------------------------------------------------------------- 6) cifernik
vig = 1.06 - 0.18 * (r / R_DIAL) ** 2
lac = 1 + 0.12 * np.exp(-((dx + 22) ** 2 + (dy + 26) ** 2) / 500.0)     # lesk laku
dial = np.array([14.0, 14, 16])[None, None, :] * (vig * lac)[..., None]
shd = 0.4 * np.clip(np.cos(np.arctan2(dy, dx) - K.TH_L), 0, 1) * np.exp(-(R_DIAL - r) / 2.5)
dial *= (1 - shd)[..., None]
comp(dial, smooth(R_DIAL, r))

def lume_shape(mask_fn, grow=0.9):
    """zlata obruba + lume vypln (mask_fn(d) = maska pro zvetseni d px)"""
    comp((0, 0, 0), np.roll(np.roll(mask_fn(grow), int(0.8 * K.S), 0), int(0.6 * K.S), 1) * 0.6)
    comp(GOLD, mask_fn(grow))
    comp(LUME, mask_fn(0.0))

R_IDX = R_DIAL - 9.0
for h in range(12):
    a = h * 30
    if h == 3:
        continue                                  # datum
    if h == 0:                                    # obraceny trojuhelnik
        def tri(d, a=a):
            al_, ac_ = radial((CX, CY), a)
            return ((al_ > R_IDX - 7 - d) & (al_ < R_IDX + 5 + d) &
                    (np.abs(ac_) < (al_ - (R_IDX - 7 - d * 1.8)) * 0.42)).astype(float)
        lume_shape(tri)
    elif h in (6, 9):                             # obdelniky
        def bar(d, a=a):
            al_, ac_ = radial((CX, CY), a)
            return ((al_ > R_IDX - 9 - d) & (al_ < R_IDX + 3 + d) & (np.abs(ac_) < 2.2 + d)).astype(float)
        lume_shape(bar)
    else:                                         # kulate body
        x, y = pt((CX, CY), R_IDX - 1.5, a)
        sdx, sdy, sr = polar((x, y))
        lume_shape(lambda d, sr=sr: smooth(3.9 + d, sr, 0.4))

# napisy (vlastni, bez znacky)
put_text("PAX", K.FONT_SERIF_B, 8.5, CX, CY - 27.0, (232, 232, 232), spacing=1.0)
put_text("S920 PERPETUAL", K.FONT_SANS_B, 4.0, CX, CY - 18.5, (232, 232, 232), spacing=0.25)
put_text("GMT-PAX II", K.FONT_SANS_B, 4.6, CX, CY + 17.0, GOLD_TXT, spacing=0.3)
put_text("SUPERLATIVE CHRONOMETER", K.FONT_SANS_B, 3.3, CX, CY + 23.5, (232, 232, 232), spacing=0.1)
put_text("OFFICIALLY CERTIFIED", K.FONT_SANS_B, 3.3, CX, CY + 28.0, (232, 232, 232), spacing=0.1)

# ---------------------------------------------------------------- 7) okenko data + lupa (cyclops)
frame, _ = rrect(DATE[0], DATE[1], 17.0, 13.0, 1.4)
comp(GOLD, frame)
win, _ = rrect(DATE[0], DATE[1], 14.5, 10.5, 1.0)
comp((246, 246, 246), win)
comp((0, 0, 0), win * np.exp(-(Y - (DATE[1] - 5.2)) / 1.0) * 0.35)
# lupa: vetsi zaobleny obdelnik, svetly lem + odlesk (vlastni zvetseni dela runtime vetsim fontem)
lens, ld = rrect(DATE[0], DATE[1], 22.0, 18.0, 4.0)
comp((255, 255, 255), np.clip(1 - np.abs(ld) * K.S / 2.5, 0, 1) * 0.35)
comp((200, 220, 255), lens * np.exp(-((X - DATE[0] + 6) ** 2 + (Y - DATE[1] + 6) ** 2) / 10.0) * 0.35)

# ---------------------------------------------------------------- 8) odlesk skla
glint = np.exp(-((dx * 0.7 + dy * 0.7 + 30) / 16.0) ** 2) * smooth(R_DIAL, r) * 0.05
comp((255, 255, 255), glint)

g_date = [K.glyph(str(d), K.FONT_COND_B, 11.0) for d in range(1, 32)]
q = K.q8
defines = [("CLK_X", q(CX)), ("CLK_Y", q(CY)), ("DATE_X", int(round(DATE[0]))), ("DATE_Y", int(round(DATE[1]))),
           ("R_BEZEL", int(R_INS_I))]
K.write_header("dial_gmt.h", "gmt", defines, {"date": g_date}, "dial_gmt_preview.png")
