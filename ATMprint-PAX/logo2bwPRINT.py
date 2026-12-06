import sys
from PIL import Image

def convert_to_c_header(image_path, output_path, var_name="logo_cs"):
    try:
        # Otevření obrázku
        img = Image.open(image_path).convert('L')
        
        # Rozměry podle zadání
        width, height = 256, 128
        
        # ANTIALIAS je starší název pro LANCZOS, funguje v 99% instalací
        # Pokud by i toto selhalo, použijeme Image.NEAREST (bez vyhlazování)
        try:
            resample_filter = Image.ANTIALIAS
        except AttributeError:
            resample_filter = Image.NEAREST
            
        img = img.resize((width, height), resample_filter)
        
        # Prahování: černá (1) vs bílá (0)
        img = img.point(lambda x: 0 if x > 128 else 1, mode='1')

        pixels = list(img.getdata())
        
        with open(output_path, 'w') as f:
            f.write("#ifndef LOGO_H\n")
            f.write("#define LOGO_H\n\n")
            f.write("#include <stdint.h>\n\n")
            f.write("#define LOGO_WIDTH_PX 256\n")
            f.write("#define LOGO_WIDTH_BYTES 32\n")
            f.write("#define LOGO_HEIGHT_PX 128\n\n")
            f.write("const unsigned char " + var_name + "[] = {\n")

            for y in range(height):
                f.write("    ")
                for x in range(0, width, 8):
                    byte = 0
                    for bit in range(8):
                        # Kontrola hranice (bezpečnostní)
                        idx = y * width + (x + bit)
                        if idx < len(pixels) and pixels[idx]:
                            byte |= (1 << (7 - bit))
                    f.write("0x{0:02X}, ".format(byte))
                f.write("\n")

            f.write("};\n\n")
            f.write("#define LOGO_H_ACTUAL (sizeof(" + var_name + ") / LOGO_WIDTH_BYTES)\n\n")
            f.write("#endif\n")
            
        print("Hotovo! Soubor uložen jako: " + output_path)

    except Exception as e:
        print("Chyba: " + str(e))

if __name__ == "__main__":
    # Ujistěte se, že soubor "vstupni_obrazek.bmp" existuje ve stejné složce
    convert_to_c_header("vstupni_obrazek.bmp", "logo.h")
