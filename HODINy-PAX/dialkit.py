# dialkit.py – spolecne funkce pro generatory ciferniku (gen_pilot.py, gen_gmt.py).
# Stejny postup jako gen_dial.py: render se supersamplingem S v logickych souradnicich
# displeje (x 0..239, y od Y0), vystup = RGB565 pole + geometrie + alfa masky do .h.
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

S = 4
W, Y0, H = 240, 33, 247
CX, CY = 120.0, 156.0

HW, HH = W * S, H * S
xs = (np.arange(HW) + 0.5) / S
ys = (np.arange(HH) + 0.5) / S + Y0
X, Y = np.meshgrid(xs, ys)

L = np.array([-0.45, -0.65, 0.62])          # svetlo zleva shora (y dolu)
L /= np.linalg.norm(L)
TH_L = math.atan2(L[1], L[0])

img = np.full((HH, HW, 3), 255.0)

FONT_SANS_B = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
FONT_COND_B = "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf"
FONT_SANS = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
FONT_SERIF_B = "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf"


def comp(color, a):
    global img
    a = np.clip(a, 0, 1)[..., None]
    c = np.asarray(color, dtype=float)
    img[:] = img * (1 - a) + c * a


def mul(f):
    img[:] = img * np.asarray(f)[..., None]


def polar(c):
    dx, dy = X - c[0], Y - c[1]
    return dx, dy, np.hypot(dx, dy)


def angle(c):
    """uhel 0..360 po smeru hodin od 12"""
    dx, dy = X - c[0], Y - c[1]
    return (np.degrees(np.arctan2(dx, -dy)) + 360) % 360


def radial(c, ang_deg):
    a = math.radians(ang_deg)
    ux, uy = math.sin(a), -math.cos(a)
    dx, dy = X - c[0], Y - c[1]
    return dx * ux + dy * uy, -dx * uy + dy * ux


def smooth(edge, v, w=0.35):
    return np.clip((edge - v) / w + 0.5, 0, 1)


def pt(c, r, ang_deg):
    a = math.radians(ang_deg)
    return c[0] + r * math.sin(a), c[1] - r * math.cos(a)


def metal(nx, ny, nz, base, spec_k=0.75, env_lo=0.22, env_k=0.48):
    """kovovy povrch (normala nx,ny,nz) – ocel nebo zlato podle base"""
    n = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx, ny, nz = nx / n, ny / n, nz / n
    diff = np.clip(nx * L[0] + ny * L[1] + nz * L[2], 0, 1)
    hv = L + np.array([0, 0, 1.0]); hv /= np.linalg.norm(hv)
    spec = np.clip(nx * hv[0] + ny * hv[1] + nz * hv[2], 0, 1) ** 40
    ry = 2 * nz * ny
    env = 0.5 + 0.5 * np.tanh(-ry * 6 - 0.3)
    k = env_lo + env_k * env + 0.30 * diff
    b = np.asarray(base, float)
    spec_col = 255 * 0.55 + b * 0.45                   # odlesk nese barvu kovu (zlato)
    out = b[None, None, :] * k[..., None] + spec_col[None, None, :] * (spec_k * spec)[..., None]
    return np.clip(out, 0, 255)


def flat_metal(base, shade):
    """kartacovany kov: base * shade (pole)"""
    return np.clip(np.asarray(base, float)[None, None, :] * shade[..., None], 0, 255)


def text_mask(txt, font, size, x, y, rot=0.0, spacing=0.0):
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
    im = im.crop(im.getbbox())
    if rot:
        im = im.rotate(-rot, resample=Image.BICUBIC, expand=True)
    full = Image.new("L", (HW, HH), 0)
    full.paste(im, (int(round(x * S - im.width / 2)), int(round((y - Y0) * S - im.height / 2))))
    return np.asarray(full, float) / 255.0


def put_text(txt, font, size, x, y, color, rot=0.0, spacing=0.0):
    comp(color, text_mask(txt, font, size, x, y, rot, spacing))


def shadow(mask, dx=3, dy=5, blur=5, k=0.45, col=(60, 55, 60)):
    sh = Image.fromarray((np.clip(mask, 0, 1) * 255).astype(np.uint8))
    sh = sh.transform(sh.size, Image.AFFINE, (1, 0, -dx * S, 0, 1, -dy * S))
    sh = sh.filter(ImageFilter.GaussianBlur(blur * S))
    comp(col, np.asarray(sh, float) / 255.0 * k)


def rrect(cx, cy, w, h, r):
    """maska zaobleneho obdelniku (stred, rozmery, polomer rohu)"""
    qx = np.abs(X - cx) - (w / 2 - r)
    qy = np.abs(Y - cy) - (h / 2 - r)
    d = np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r
    return np.clip(0.5 - d * S / 1.5, 0, 1), d


def glyph(txt, font, size, spacing=0.0):
    """samostatna alfa maska textu v rozliseni displeje (uint8 h x w)"""
    f = ImageFont.truetype(font, int(round(size * S)))
    ws = [f.getlength(ch) for ch in txt]
    tw = sum(ws) + spacing * S * max(len(txt) - 1, 0)
    asc, desc = f.getmetrics()
    im = Image.new("L", (int(tw) + 4 * S, asc + desc + 4 * S), 0)
    d = ImageDraw.Draw(im)
    cx = 2 * S
    for ch, w_ in zip(txt, ws):
        d.text((cx, 2 * S), ch, font=f, fill=255)
        cx += w_ + spacing * S
    bb = im.getbbox()
    im = im.crop(bb)
    # zarovnat na nasobky S, at je zmenseni presne
    w2 = (im.width + S - 1) // S * S
    h2 = (im.height + S - 1) // S * S
    can = Image.new("L", (w2, h2), 0)
    can.paste(im, ((w2 - im.width) // 2, (h2 - im.height) // 2))
    return np.asarray(can.resize((w2 // S, h2 // S), Image.BOX), dtype=np.uint8)


def q8(v):
    return int(round(v * 256))


def write_header(path, prefix, defines, glyphsets, preview):
    """defines: [(jmeno, hodnota)], glyphsets: {jmeno: [maska, ...]}"""
    small = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).resize((W, H), Image.BOX)
    small.save(preview)
    a = np.asarray(small, float)
    bayer = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0 - 0.5
    by = np.tile(bayer, (H // 4 + 1, W // 4 + 1))[:H, :W]
    r5 = np.clip(np.round(a[..., 0] / 255 * 31 + by * 0.9), 0, 31).astype(int)
    g6 = np.clip(np.round(a[..., 1] / 255 * 63 + by * 0.9), 0, 63).astype(int)
    b5 = np.clip(np.round(a[..., 2] / 255 * 31 + by * 0.9), 0, 31).astype(int)
    px = (r5 << 11) | (g6 << 5) | b5
    P = prefix.upper()
    with open(path, "w") as f:
        f.write(f"// vygenerovano {preview.replace('_preview.png', '')} (dialkit.py) – needitovat rucne\n")
        f.write(f"#ifndef {P}_BG_H\n#define {P}_BG_H\n\n")
        f.write(f"#define {P}_Y0 {Y0}\n#define {P}_W {W}\n#define {P}_H {H}\n")
        for n, v in defines:
            f.write(f"#define {P}_{n} {v}\n")
        f.write("\n")
        for name, masks in glyphsets.items():
            # vsechny masky sady do jednoho pole: offset, w, h
            offs, data = [], []
            for m in masks:
                offs.append((len(data), m.shape[1], m.shape[0]))
                data.extend(int(v) for v in m.flatten())
            f.write(f"static const uint8_t {prefix}_{name}_px[{len(data)}] = {{")
            for i, v in enumerate(data):
                if i % 32 == 0:
                    f.write("\n  ")
                f.write(f"{v},")
            f.write("\n};\n")
            f.write(f"static const uint16_t {prefix}_{name}[{len(masks)}][3] = {{ // offset, w, h\n")
            for o in offs:
                f.write(f"  {{{o[0]},{o[1]},{o[2]}}},\n")
            f.write("};\n\n")
        f.write(f"static const uint16_t {prefix}_bg[{P}_H][{P}_W] = {{\n")
        for rrow in px:
            f.write("  {" + ",".join("0x%04X" % int(v) for v in rrow) + "},\n")
        f.write("};\n\n#endif\n")
    print("ok:", path, preview)
