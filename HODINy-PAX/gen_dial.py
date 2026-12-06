#!/usr/bin/env python3
# -----------------------------------------------------------------------------
# gen_dial.py – offline render staticke casti ciferniku pro uvodni obrazovku
# (styl "Grand Complication": lososovy cifernik, ocelove pouzdro, reminek).
#
# Vystup: dial_bg.h – RGB565 pole v LOGICKYCH souradnicich displeje
#         (240 sirka, radky = y od DIAL_Y0) + geometrie pro runtime (hodiny.c).
# Ruciky, faze mesice a ukazatele se kresli za behu v hodiny.c.
#
# Pouziti:  python3 gen_dial.py   (vytvori dial_bg.h a dial_preview.png)
# -----------------------------------------------------------------------------
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

S = 4                           # supersampling
W, Y0, H = 240, 33, 247         # oblast na displeji: x 0..239, y 33..279
CX, CY = 120.0, 156.0           # stred hodin (souradnice displeje)
R_DIAL, R_BEZEL, R_CASE = 93.0, 97.0, 106.0
R_NUM = 74.0                    # polomer cislic
R_GUIL = 58.0                   # guilos (hobnail) uvnitr tohoto polomeru
SUB_R = 25.0
SUBT = (CX, CY - 42.0)          # horni subdial: 24h
SUBB = (CX, CY + 42.0)          # dolni subdial: datum + mesic
FANL = (CX - 30.0, CY)          # vlevo: baterie
FANR = (CX + 30.0, CY)          # vpravo: den v tydnu
FAN_R = 19.0
MOON_WIN_C = (SUBB[0], SUBB[1] - 2.0)
MOON_WIN_R = 10.0
MOON_C = (SUBB[0], SUBB[1] - 7.0)
MOON_R = 5.0

FONT_NUM = "/usr/share/fonts/truetype/noto/NotoSerif-BoldItalic.ttf"
FONT_TXT = "/usr/share/fonts/truetype/noto/NotoSerif-Bold.ttf"
FONT_TINY = "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf"

HW, HH = W * S, H * S
xs = (np.arange(HW) + 0.5) / S
ys = (np.arange(HH) + 0.5) / S + Y0
X, Y = np.meshgrid(xs, ys)

img = np.full((HH, HW, 3), 255.0)

L = np.array([-0.45, -0.65, 0.62])          # svetlo zleva shora (y dolu)
L /= np.linalg.norm(L)
TH_L = math.atan2(L[1], L[0])


def comp(color, a):
    """alpha composite: color = tuple nebo pole (HH,HW,3), a = pole 0..1"""
    global img
    a = np.clip(a, 0, 1)[..., None]
    c = np.asarray(color, dtype=float)
    img = img * (1 - a) + c * a


def polar(c):
    dx, dy = X - c[0], Y - c[1]
    return dx, dy, np.hypot(dx, dy)


def radial(c, ang_deg):
    """souradnice podel/napric paprsku; uhel po smeru hodin od 12"""
    a = math.radians(ang_deg)
    ux, uy = math.sin(a), -math.cos(a)
    dx, dy = X - c[0], Y - c[1]
    return dx * ux + dy * uy, -dx * uy + dy * ux


def smooth(edge, v, w=0.35):
    return np.clip((edge - v) / w + 0.5, 0, 1)


def steel_shade(nx, ny, nz, base=(196, 200, 206)):
    n = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx, ny, nz = nx / n, ny / n, nz / n
    diff = np.clip(nx * L[0] + ny * L[1] + nz * L[2], 0, 1)
    hv = L + np.array([0, 0, 1.0]); hv /= np.linalg.norm(hv)
    spec = np.clip(nx * hv[0] + ny * hv[1] + nz * hv[2], 0, 1) ** 40
    ry = 2 * nz * ny                           # odraz pohledu: y slozka
    env = 0.5 + 0.5 * np.tanh(-ry * 6 - 0.3)    # nahore svetla obloha, dole tma
    k = 0.22 + 0.48 * env + 0.30 * diff
    out = np.asarray(base, float)[None, None, :] * k[..., None] + 255 * 0.75 * spec[..., None]
    return np.clip(out, 0, 255)


def text_mask(txt, font, size, x, y, rot=0.0, spacing=0.0):
    """maska textu vycentrovaneho na (x,y) v souradnicich displeje"""
    f = ImageFont.truetype(font, int(round(size * S)))
    if spacing:
        ws = [f.getlength(ch) for ch in txt]
        tw = sum(ws) + spacing * S * (len(txt) - 1)
    else:
        tw = f.getlength(txt)
    asc, desc = f.getmetrics()
    pad = int(size * S)
    im = Image.new("L", (int(tw) + 2 * pad, asc + desc + 2 * pad), 0)
    d = ImageDraw.Draw(im)
    if spacing:
        cx = pad
        for ch, w_ in zip(txt, ws):
            d.text((cx, pad), ch, font=f, fill=255)
            cx += w_ + spacing * S
    else:
        d.text((pad, pad), txt, font=f, fill=255)
    bb = im.getbbox()
    im = im.crop(bb)
    if rot:
        im = im.rotate(-rot, resample=Image.BICUBIC, expand=True)
    full = Image.new("L", (HW, HH), 0)
    px = int(round(x * S - im.width / 2))
    py = int(round((y - Y0) * S - im.height / 2))
    full.paste(im, (px, py))
    return np.asarray(full, float) / 255.0


def put_text(txt, font, size, x, y, color, rot=0.0, spacing=0.0):
    comp(color, text_mask(txt, font, size, x, y, rot, spacing))


def arc_text(txt, font, size, c, r, a_mid, color, step_deg, inner=True):
    """text po oblouku (dolni oblouk – citelny zleva doprava)"""
    n = len(txt)
    for i, ch in enumerate(txt):
        a = a_mid + (i - (n - 1) / 2) * (-step_deg if inner else step_deg)
        ar = math.radians(a)
        x = c[0] + r * math.sin(ar)
        y = c[1] - r * math.cos(ar)
        rot = a + 180 if inner else a
        if ch != " ":
            put_text(ch, font, size, x, y, color, rot=rot)


# -----------------------------------------------------------------------------
# 1) reminek (aligator) nahore a dole
# -----------------------------------------------------------------------------
rng = np.random.default_rng(7)
strap = (np.abs(X - CX) < 43) & ((Y < CY - R_CASE + 8) | (Y > CY + R_CASE - 8))
# supiny: radky ~5 px, sloupce s nahodnym posunem
row = np.floor((Y - Y0) / 5.0)
off = (row * 3.7) % 7.0
col = np.floor((X - CX + 44 + off) / 7.0)
u = ((X - CX + 44 + off) / 7.0) % 1.0 - 0.5
v = ((Y - Y0) / 5.0) % 1.0 - 0.5
dome = np.clip(1 - (u * u + v * v) * 3.2, 0, 1)
groove = (np.maximum(np.abs(u), np.abs(v)) > 0.43)
edge = np.clip(1 - np.abs(X - CX) / 44.0, 0, 1) ** 0.35
lv = 16 + 30 * dome * (0.5 + 0.5 * np.clip(-(u + v), -1, 1)) * edge + 8 * edge
lv = np.where(groove, 9, lv)
comp(np.stack([lv, lv, lv * 1.04], -1), strap.astype(float))

# -----------------------------------------------------------------------------
# 2) stin hodinek na bilem pozadi
# -----------------------------------------------------------------------------
dx, dy, r = polar((CX, CY))
body = (r < R_CASE + 1).astype(float)
for sx in (-1, 1):
    body = np.maximum(body, ((np.abs(X - CX - sx * 52) < 10) &
                             (np.abs(Y - CY) > R_CASE - 40)).astype(float) * (np.abs(Y - CY) < 124))
sh = Image.fromarray((body * 255).astype(np.uint8))
sh = sh.transform(sh.size, Image.AFFINE, (1, 0, -3 * S, 0, 1, -5 * S))
sh = sh.filter(ImageFilter.GaussianBlur(5 * S))
comp((60, 55, 60), np.asarray(sh, float) / 255.0 * 0.45)

# -----------------------------------------------------------------------------
# 3) usi (lugs)
# -----------------------------------------------------------------------------
for sx in (-1, 1):
    lx = X - (CX + sx * 52)
    m = (np.abs(lx) < 9) & (np.abs(Y - CY) > R_CASE - 40) & (np.abs(Y - CY) < 122)
    # zaobleni konce
    yy = np.abs(Y - CY)
    endc = (yy > 116) & (lx * lx + (yy - 116) ** 2 > 9 * 9)
    m = m & ~endc
    nx = lx / 9.0
    col_ = steel_shade(nx, np.zeros_like(nx) - 0.15 * np.sign(Y - CY), np.sqrt(np.clip(1 - nx * nx, 0.05, 1)))
    comp(col_, m.astype(float))

# -----------------------------------------------------------------------------
# 4) tlacitka + korunka
# -----------------------------------------------------------------------------
for a in (60, 120, 240, 300):
    al, ac = radial((CX, CY), a)
    m = (al > R_CASE - 4) & (al < R_CASE + 5.5) & (np.abs(ac) < 4.2)
    m2 = (al > R_CASE - 4) & (al < R_CASE + 2) & (np.abs(ac) < 5.2)   # objimka
    t = np.clip(ac / 5.2, -1, 1)
    ar = math.radians(a)
    nx = -t * math.cos(ar) + 0.0
    ny = -t * math.sin(ar)
    col_ = steel_shade(nx * 0.9 + math.sin(ar) * 0.2, ny * 0.9 - math.cos(ar) * 0.2, np.sqrt(np.clip(1 - t * t, 0.05, 1)))
    comp(col_ * 0.92, (m2 | m).astype(float))
al, ac = radial((CX, CY), 90)
m = (al > R_CASE - 4) & (al < R_CASE + 9) & (np.abs(ac) < 7.5)
t = np.clip(ac / 7.5, -1, 1)
knurl = 0.78 + 0.22 * np.cos(ac * 2 * math.pi / 1.5)
col_ = steel_shade(np.zeros_like(t) + 0.15, t, np.sqrt(np.clip(1 - t * t, 0.05, 1))) * knurl[..., None]
cap = (al > R_CASE + 7.5)
col_ = np.where(cap[..., None], col_ * 0.85 + 20, col_)
comp(col_, m.astype(float))

# -----------------------------------------------------------------------------
# 5) pouzdro + luneta
# -----------------------------------------------------------------------------
dx, dy, r = polar((CX, CY))
q = np.clip((r - R_BEZEL) / (R_CASE - R_BEZEL), 0, 1)
nr = q ** 1.3 * 0.97
nz = np.sqrt(1 - nr * nr)
cs, sn = dx / np.maximum(r, 1e-6), dy / np.maximum(r, 1e-6)
case_col = steel_shade(nr * cs, nr * sn, nz)
comp(case_col, smooth(R_CASE, r))
# rovna lestena luneta (mirne kuzelova dovnitr)
bez_col = steel_shade(-0.28 * cs, -0.28 * sn, np.ones_like(r) * 0.96, base=(210, 214, 220))
comp(bez_col, smooth(R_BEZEL, r))
comp((90, 92, 98), smooth(R_BEZEL + 0.35, r) * (1 - smooth(R_BEZEL - 0.35, r)))   # spara
comp((70, 70, 76), smooth(R_DIAL + 0.6, r))

# -----------------------------------------------------------------------------
# 6) cifernik – losos
# -----------------------------------------------------------------------------
base = np.array([234.0, 176.0, 150.0])
vig = 1.04 - 0.11 * (r / R_DIAL) ** 2
noise = 1 + (rng.random(r.shape) - 0.5) * 0.025
dial = base[None, None, :] * (vig * noise)[..., None]
# stin od lunety na okraji
shadow = 0.30 * np.clip(np.cos(np.arctan2(dy, dx) - TH_L), 0, 1) * np.exp(-(R_DIAL - r) / 2.0)
shadow += 0.10 * np.exp(-(R_DIAL - r) / 1.0)
dial *= (1 - shadow)[..., None]
comp(dial, smooth(R_DIAL, r))

# guilos "clous de Paris"
p = 3.6
u = ((dx / p) + 0.5) % 1.0 - 0.5
v = ((dy / p) + 0.5) % 1.0 - 0.5
fac = np.where(np.abs(u) > np.abs(v), np.where(u < 0, 0.07, -0.06), np.where(v < 0, 0.10, -0.10))
fac = np.where(np.maximum(np.abs(u), np.abs(v)) > 0.43, -0.16, fac)
gm = smooth(R_GUIL, r, 0.5)
img = img * (1 + fac * gm)[..., None]
ring = np.exp(-((r - R_GUIL - 0.3) / 0.45) ** 2)
img = img * (1 - 0.25 * ring)[..., None]

# -----------------------------------------------------------------------------
# 7) minutova draha (railway)
# -----------------------------------------------------------------------------
INK = (28, 22, 22)
R_TO, R_TI = R_DIAL - 3.0, R_DIAL - 8.0
for rr in (R_TO, R_TI):
    comp(INK, np.exp(-((r - rr) / 0.32) ** 2) * 0.95)
for i in range(60):
    al, ac = radial((CX, CY), i * 6)
    big = (i % 5 == 0)
    hw = 0.55 if big else 0.3
    r0 = R_TI - (2.0 if big else 0)
    comp(INK, ((al > r0) & (al < R_TO)).astype(float) * smooth(hw, np.abs(ac), 0.3))

# -----------------------------------------------------------------------------
# 8) cislice (Breguet-like serif), bez 6
# -----------------------------------------------------------------------------
for h in range(1, 13):
    if h == 6:
        continue
    a = math.radians(h * 30)
    rr = R_NUM + (2.0 if h == 12 else 0)
    x = CX + rr * math.sin(a)
    y = CY - rr * math.cos(a)
    put_text(str(h), FONT_NUM, 20.0, x, y, INK)

# -----------------------------------------------------------------------------
# 9) vejire (fans): baterie vlevo, den v tydnu vpravo
# -----------------------------------------------------------------------------
def fan(c, a0, a1, labels, lab_r, tick_n):
    fdx, fdy, fr = polar(c)
    ang = (np.degrees(np.arctan2(fdx, -fdy)) + 360) % 360
    lo, hi = min(a0, a1) - 8, max(a0, a1) + 8
    angm = (ang > lo) & (ang < hi)
    sect = smooth(FAN_R + 8.5, fr) * angm
    vg = 1.04 - 0.06 * (fr / (FAN_R + 8.5)) ** 2
    comp(base[None, None, :] * vg[..., None], sect)
    # tenka linka po obvodu vysece
    comp(INK, np.exp(-((fr - FAN_R - 8.5) / 0.35) ** 2) * angm * 0.6)
    # oblouk + rysky
    arcm = np.exp(-((fr - FAN_R) / 0.35) ** 2) * ((ang > min(a0, a1) - 0.5) & (ang < max(a0, a1) + 0.5))
    comp(INK, arcm)
    for i in range(tick_n):
        a = a0 + (a1 - a0) * i / (tick_n - 1)
        al, ac = radial(c, a)
        major = (i == 0 or i == tick_n - 1 or (tick_n == 5 and i == 2))
        r1 = FAN_R + (3.2 if major else 2.0)
        comp(INK, ((al > FAN_R) & (al < r1)).astype(float) * smooth(0.45 if major else 0.3, np.abs(ac), 0.3))
    for (a, t) in labels:
        ar = math.radians(a)
        put_text(t, FONT_TINY, 6.0, c[0] + lab_r * math.sin(ar), c[1] - lab_r * math.cos(ar), INK)

fan(FANL, 210, 330, [(210, "0"), (330, "F")], FAN_R + 6.5, 5)
fan(FANR, 30, 150, [(30 + i * 20, ch) for i, ch in enumerate("MTWTFSS")], FAN_R + 6.0, 7)

# -----------------------------------------------------------------------------
# 10) subdialy
# -----------------------------------------------------------------------------
def subdial(c):
    sdx, sdy, sr = polar(c)
    az = 1 + 0.035 * np.sin(sr * 2 * math.pi / 1.4)
    vg = 1.05 - 0.05 * (sr / SUB_R) ** 2
    col_ = base[None, None, :] * (az * vg)[..., None]
    shd = 0.28 * np.clip(np.cos(np.arctan2(sdy, sdx) - TH_L), 0, 1) * np.exp(-(SUB_R - sr) / 1.6)
    hil = 0.10 * np.clip(-np.cos(np.arctan2(sdy, sdx) - TH_L), 0, 1) * np.exp(-(SUB_R - sr) / 0.8)
    col_ = col_ * (1 - shd + hil)[..., None]
    comp(col_, smooth(SUB_R, sr))
    comp(INK, np.exp(-((sr - SUB_R) / 0.4) ** 2) * 0.8)
    return sdx, sdy, sr

# horni: 24 hodin
subdial(SUBT)
for i in range(24):
    al, ac = radial(SUBT, i * 15)
    major = (i % 6 == 0)
    r0 = SUB_R - (4.5 if major else 2.8)
    comp(INK, ((al > r0) & (al < SUB_R - 0.8)).astype(float) * smooth(0.5 if major else 0.28, np.abs(ac), 0.3))
for i, t in ((0, "24"), (6, "6"), (12, "12"), (18, "18")):
    a = math.radians(i * 15)
    rr = SUB_R - 10.0
    put_text(t, FONT_TINY, 6.5, SUBT[0] + rr * math.sin(a), SUBT[1] - rr * math.cos(a), INK)
for i in (3, 9, 15, 21):
    a = math.radians(i * 15)
    rr = SUB_R - 8.5
    sdx, sdy, sr = polar((SUBT[0] + rr * math.sin(a), SUBT[1] - rr * math.cos(a)))
    comp(INK, smooth(0.7, sr, 0.3))
put_text("HACKED", FONT_TINY, 5.0, SUBT[0], SUBT[1] + 7.5, (80, 50, 40), spacing=0.3)

# dolni: datum + okenko mesice
subdial(SUBB)
for d in range(1, 32):
    a = (d - 1) * 360.0 / 31
    al, ac = radial(SUBB, a)
    labeled = d in (1, 5, 10, 15, 20, 25)
    if labeled:
        ar = math.radians(a)
        rr = SUB_R - 6.0
        put_text(str(d), FONT_TINY, 6.0, SUBB[0] + rr * math.sin(ar), SUBB[1] - rr * math.cos(ar), INK)
    comp(INK, ((al > SUB_R - (2.6 if labeled else 1.8)) & (al < SUB_R - 0.6)).astype(float)
         * smooth(0.4 if labeled else 0.25, np.abs(ac), 0.3))

# okenko mesice: horni pulkruh s nocni oblohou
wdx, wdy, wr = polar(MOON_WIN_C)
win = smooth(MOON_WIN_R, wr) * smooth(0.0, wdy, 0.3)
sky = np.stack([np.full_like(wr, 18), np.full_like(wr, 34), np.full_like(wr, 96)], -1)
sky = sky * (0.75 + 0.35 * np.clip(-wdy / MOON_WIN_R, 0, 1))[..., None]
comp(sky, win)
for (sx_, sy_, sz) in ((-7.0, -2.0, 0.9), (6.5, -3.0, 0.8), (-4.0, -6.5, 0.6), (4.0, -7.5, 0.7),
                       (-8.0, -4.8, 0.5), (8.3, -1.2, 0.5)):
    sdx_, sdy_, sr_ = polar((MOON_WIN_C[0] + sx_, MOON_WIN_C[1] + sy_))
    star = np.clip(1 - (np.abs(sdx_) * np.abs(sdy_) * 4 + sr_ * 0.9) / sz, 0, 1)
    comp((255, 230, 150), star * win)
# zlata obruba okenka
rim = (np.exp(-((wr - MOON_WIN_R) / 0.4) ** 2) * (wdy < 0.3) +
       np.exp(-(wdy / 0.4) ** 2) * (wr < MOON_WIN_R + 0.3))
comp((150, 110, 60), np.clip(rim, 0, 1))
put_text("PRAHA", FONT_TINY, 5.0, SUBB[0], SUBB[1] + 8.5, (80, 50, 40), spacing=0.4)

# -----------------------------------------------------------------------------
# 11) napisy uprostred
# -----------------------------------------------------------------------------
put_text("PAX", FONT_TXT, 8.2, CX, CY - 10.5, INK, spacing=1.0)
put_text("S920", FONT_TXT, 8.2, CX, CY + 11.0, INK, spacing=0.6)

# -----------------------------------------------------------------------------
# vystup
# -----------------------------------------------------------------------------
small = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).resize((W, H), Image.BOX)
small.save("dial_preview.png")
a = np.asarray(small, float)
bayer = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0 - 0.5
by = np.tile(bayer, (H // 4 + 1, W // 4 + 1))[:H, :W]
r5 = np.clip(np.round(a[..., 0] / 255 * 31 + by * 0.9), 0, 31).astype(int)
g6 = np.clip(np.round(a[..., 1] / 255 * 63 + by * 0.9), 0, 63).astype(int)
b5 = np.clip(np.round(a[..., 2] / 255 * 31 + by * 0.9), 0, 31).astype(int)
px = (r5 << 11) | (g6 << 5) | b5

# maska okenka mesice (pro runtime)
wm = Image.fromarray((np.clip(win, 0, 1) * 255).astype(np.uint8)).resize((W, H), Image.BOX)
wm = np.asarray(wm)
ys_, xs_ = np.nonzero(wm)
mx0, mx1, my0, my1 = xs_.min(), xs_.max() + 1, ys_.min(), ys_.max() + 1
mask = wm[my0:my1, mx0:mx1]


def q8(v):
    return int(round(v * 256))


with open("dial_bg.h", "w") as f:
    f.write("// vygenerovano gen_dial.py – needitovat rucne\n")
    f.write("#ifndef DIAL_BG_H\n#define DIAL_BG_H\n\n")
    f.write(f"#define DIAL_Y0 {Y0}\n#define DIAL_W {W}\n#define DIAL_H {H}\n\n")
    f.write("// geometrie (Q8, souradnice displeje, stred pixelu = x+0.5)\n")
    for name, (x, y) in (("CLK", (CX, CY)), ("SUBT", SUBT), ("SUBB", SUBB),
                         ("FANL", FANL), ("FANR", FANR), ("MOON", MOON_C)):
        f.write(f"#define {name}_X {q8(x)}\n#define {name}_Y {q8(y)}\n")
    f.write(f"#define MOON_R {q8(MOON_R)}\n")
    f.write("// uhly ve stupnich, po smeru hodin od 12\n")
    f.write("#define FANL_A0 210  // baterie 0 %\n#define FANL_A1 330  // baterie 100 %\n")
    f.write("#define FANR_A0 30   // pondeli\n#define FANR_STEP 20\n\n")
    f.write(f"#define MOONM_X {mx0}\n#define MOONM_Y {my0 + Y0}\n")
    f.write(f"#define MOONM_W {mx1 - mx0}\n#define MOONM_H {my1 - my0}\n")
    f.write("static const uint8_t moon_mask[MOONM_H][MOONM_W] = {\n")
    for rrow in mask:
        f.write("  {" + ",".join(str(int(v)) for v in rrow) + "},\n")
    f.write("};\n\n")
    f.write("static const uint16_t dial_bg[DIAL_H][DIAL_W] = {\n")
    for rrow in px:
        f.write("  {" + ",".join("0x%04X" % int(v) for v in rrow) + "},\n")
    f.write("};\n\n#endif\n")
print("ok: dial_bg.h, dial_preview.png", (mx0, my0 + Y0, mx1 - mx0, my1 - my0))
