#!/bin/bash

echo presouvam jen PAXGBC

python3 /home/tp/prolin-xcb-client/client.py ACM0 push /home/tp/prolin-xcb-client/JieFeng/paxgbc/build/libpaxgbc.so /data/app/MAINAPP/lib/PAXGBC.so

cd ~/prolin-xcb-client/JieFeng/paxgbc/_roms
#python3 /home/tp/prolin-xcb-client/client.py ACM0 push ~/prolin-xcb-client/JieFeng/paxgbc/build/libpaxgbc.so /data/app/MAINAPP/lib/PAXGBC.so
#python3 /home/tp/prolin-xcb-client/client.py ACM0 push ~/prolin-xcb-client/JieFeng/paxgbc/build/rom.gbc /data/app/MAINAPP/lib/Tetris.gbc
#python3 /home/tp/prolin-xcb-client/client.py ACM0 push ~/prolin-xcb-client/JieFeng/paxgbc/build/zelda.gbc /data/app/MAINAPP/lib/Zelda.gbc
#python3 /home/tp/prolin-xcb-client/client.py ACM0 push ~/prolin-xcb-client/JieFeng/paxgbc/build/Mario.gbc /data/app/MAINAPP/lib/Mario.gbc
python3 /home/tp/prolin-xcb-client/client.py ACM0 push ~/prolin-xcb-client/JieFeng/paxgbc/bbmode1_8x8.png /data/app/MAINAPP/lib/bbmode1_8x8.png

echo presouvame ROMS

# POZN.: nahravaji se jen .gbc primo v _roms/ (glob ./*.gbc).
# Nechtene ROMy (necht. jen TOP 10) jsou presunute do _roms/backup/,
# ktera je podslozka => glob ji nebere => na PAX se nenahraji.
# Chces nekterou vratit? Presun ji z backup/ zpet do _roms/.

# Počítadlo pro číslování souborů
counter=1
source_dir="."
# Procházení všech .gbc souborů ve zdrojové složce
for file in "$source_dir"/*.gbc; do
    # Kontrola, zda soubor existuje
    if [ ! -e "$file" ]; then
        echo "Žádné .gbc soubory nebyly nalezeny ve složce '$source_dir'."
        exit 0
    fi

    # Získání názvu souboru bez cesty
    filename=$(basename "$file")

    # Nahrazení mezer podtržítky v názvu souboru
    filename=${filename// /_}
    filename=${filename//(/_}
    filename=${filename//)/_}
    filename=${filename//&/_}

    # Prvních pět znaků z názvu souboru (bez přípony)
    base_name=${filename%%.*} # Odebrání přípony

    short_name=${base_name:0:8} # Prvních 8 znaků

    # Vytvoření nového názvu s pořadovým číslem
    new_name=$(printf "%03d%s.gbc" "$counter" "$short_name")

    # Přesun souboru do cílové složky s novým názvem
    #  cp "$file" "$destination_dir/$new_name"
   echo $counter
   
     # Přesun nebo kopírování souboru na základě čítače
#    if [[ $counter == 2* ]]; then
#        python3 /home/tp/prolin-xcb-client/client.py ACM0 push "$file" "/data/app/MAINAPP/lib/$new_name"
#        echo "ne "
#    else
        python3 /home/tp/prolin-xcb-client/client.py ACM0 push "$file" "/data/app/MAINAPP/lib/roms/$new_name"
#        echo "roms"
#    fi

    # Zvýšení čítače
    counter=$((counter + 1))
done

echo "Všechny soubory byly přesunuty a přejmenovány."

