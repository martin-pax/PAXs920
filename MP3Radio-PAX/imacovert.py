from PIL import Image
import os

input_dir = "skin_raw"
output_dir = "skin"
os.makedirs(output_dir, exist_ok=True)

for fname in os.listdir(input_dir):
    if not fname.lower().endswith(".bmp"):
        continue
    src_path = os.path.join(input_dir, fname)
    base = os.path.splitext(fname)[0]
    out_path = os.path.join(output_dir, base + "_rgb565.raw")

    print(f"Converting {src_path} → {out_path}")

    im = Image.open(src_path).convert("RGB")
    w, h = im.size
    pixels = list(im.getdata())

    with open(out_path, "wb") as f:
        for r, g, b in pixels:
            # RGB565
            val = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            f.write(val.to_bytes(2, byteorder="big"))

