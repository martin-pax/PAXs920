# echo cekej Valime rockbox.so misto playwav
 python3 ../client.py ACM0 push  /home/tp/prolin-xcb-client/Rockbox/rockbox.so /data/app/MAINAPP/lib/rockbox.so
 
 python3 ../client.py ACM0 push  /home/tp/prolin-xcb-client/Rockbox/libSDL-1.2.so.0.11.5 /data/app/MAINAPP/lib/libSDL-1.2.so.0
# python3 ../client.py ACM0 push "/home/tp/prolin-xcb-client/Rockbox/01-Modern Talking - You Can Win If You Want.mp3" "/data/app/MAINAPP/rockbox/01-Modern Talking - You Can Win If You Want.mp3"
  python3 ../client.py ACM0 push "/home/tp/prolin-xcb-client/Rockbox/JestervPisku.mp3" "/data/app/MAINAPP/rockbox/JestervPisku.mp3"
echo cekej na list dat


source_dir="rockbox"

# Vygeneruje seznam souborů (pouze soubory, ne adresáře) včetně podadresářů
filelst=$(find "$source_dir" -type f -print)

# Inicializace čítače
counter=1

# Procházení všech souborů ze seznamu
for file in $filelst; do
    # Kontrola, zda soubor existuje
    if [ ! -e "$file" ]; then
        echo "Žádné soubory nebyly nalezeny ve složce '$source_dir'."
        exit 0
    fi

    # Získání názvu souboru bez cesty (volitelné)
    filename=$(basename "$file")

    # Vypíše číslo a cestu k souboru
    echo "[$counter] of [377] $file"
    ls -la $file

    # (Volitelně) Můžeš sem vložit další příkazy, např. volání Python skriptu:
  python3 /home/tp/prolin-xcb-client/client.py ACM0 push "$file" "/data/app/MAINAPP/$file"

    # Zvýšení čítače
    counter=$((counter + 1))
done

echo "Všechny soubory byly přesunuty a přejmenovány."



python3 ../client.py ACM0 ls /data/app/MAINAPP/rockbox





