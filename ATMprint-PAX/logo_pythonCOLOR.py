import sys
import os
import io
import cairosvg
from PIL import Image

# --- NASTAVENÍ ---
INPUT_FILE = "logo.svg"       
OUTPUT_FILE = "logo_color.h"  
MAX_WIDTH = 240               

def rgb888_to_rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)

def main():
    if not os.path.exists(INPUT_FILE):
        print(f"CHYBA: Soubor '{INPUT_FILE}' nenalezen.")
        return

    print(f"Načítám {INPUT_FILE}...")

    try:
        png_data = cairosvg.svg2png(url=INPUT_FILE)
    except Exception as e:
        print(f"CHYBA: {e}")
        return

    img = Image.open(io.BytesIO(png_data))
    
    orig_w, orig_h = img.size
    ratio = MAX_WIDTH / float(orig_w)
    new_h = int(orig_h * ratio)
    
    # OPRAVA ZDE: Používáme starší kompatibilní konstantu pro Resize
    try:
        # Nové verze Pillow
        resample_method = Image.Resampling.LANCZOS
    except AttributeError:
        # Staré verze Pillow (Image.ANTIALIAS je alias pro LANCZOS)
        resample_method = Image.ANTIALIAS

    img = img.resize((MAX_WIDTH, new_h), resample_method)
    
    bg = Image.new("RGB", img.size, (255, 255, 255))
    if img.mode == 'RGBA':
        bg.paste(img, (0, 0), img)
        img = bg
    else:
        img = img.convert("RGB")

    width, height = img.size
    print(f"Generuji C pole {width}x{height}...")

    with open(OUTPUT_FILE, "w") as f:
        f.write(f"#ifndef LOGO_COLOR_H\n#define LOGO_COLOR_H\n\n")
        f.write(f"#define LOGO_W {width}\n")
        f.write(f"#define LOGO_H {height}\n\n")
        f.write(f"const unsigned short logo_rgb565[] = {{\n")

        pixels = list(img.getdata())
        count = 0
        
        for r, g, b in pixels:
            val = rgb888_to_rgb565(r, g, b)
            f.write(f"0x{val:04X}, ")
            count += 1
            if count % 12 == 0:
                f.write("\n")
        
        f.write("\n};\n\n#endif")

    print("HOTOVO.")

if __name__ == "__main__":
    main()
