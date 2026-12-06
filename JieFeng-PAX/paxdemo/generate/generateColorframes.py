import sys
import cv2
import time
from tqdm import tqdm

# Ověření argumentů
if len(sys.argv) < 2:
    print("Použití: python script.py <cesta_k_videu>")
    sys.exit()

# Načtení videa
cap = cv2.VideoCapture(sys.argv[1])

# Kontrola, zda se video podařilo otevřít
if not cap.isOpened():
    print("Chyba při otevírání video souboru")
    sys.exit()

# Získání počtu snímků a FPS
frame_count = int(cap.get(cv2.CAP_PROP_FRAME_COUNT))
fps = cap.get(cv2.CAP_PROP_FPS)

# Příprava ukazatele průběhu
t = tqdm(total=frame_count)

# Otevření souboru pro zápis
with open('video.frames', 'wb') as f:
    # Zápis hlavičky: FPS, šířka a výška
    f.write(f"{fps},{240},{180}\n".encode('utf-8'))  # Meta informace: FPS, šířka, výška
    
    while cap.isOpened():
        # Čtení snímku
        ret, frame = cap.read()
        if not ret:
            break
        
        t.update(1)
        
        # Změna velikosti snímku
        frame = cv2.resize(frame, (240, 180))
        
        # Převod na odstíny šedi
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        
        # RLE komprese
        vid_rle_arr = b""
        prev_pix = -1
        cur_cnt = 0
        for row in gray:
            for col in row:
                if cur_cnt == 127:  # Omezení počtu na 127 (pro byte velikost)
                    vid_rle_arr += bytes([127 | (prev_pix << 7)])
                    cur_cnt = 0

                cur_pix = 1 if col > 127 else 0  # Převod na binární hodnoty

                if cur_pix != prev_pix:
                    if cur_cnt > 0:
                        vid_rle_arr += bytes([cur_cnt | (prev_pix << 7)])
                    prev_pix = cur_pix
                    cur_cnt = 1
                else:
                    cur_cnt += 1

        # Zapsání zbývajících dat
        if cur_cnt > 0:
            vid_rle_arr += bytes([cur_cnt | (prev_pix << 7)])

        # Zápis komprimovaných dat do souboru
        f.write(vid_rle_arr)
        
        # Pauza mezi snímky, aby odpovídala FPS videa
        time.sleep(max(0, 1 / fps - (time.time() % (1 / fps))))

# Zavření objektů
t.close()
cap.release()

