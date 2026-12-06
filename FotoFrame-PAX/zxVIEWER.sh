
echo vnikde nic a instalace obrazku do lib

arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o ZXVIEW.so zxviewer.c -nostartfiles -static 
python3 /home/prolin-xcb-client/client.py ACM0 push ZXVIEW.so /data/app/MAINAPP/lib/PMI80.so

#python3 /home/prolin-xcb-client/client.py ACM0 push ZXVIEW.so /data/app/MAINAPP/lib/libosal.so
#python3 /home/prolin-xcb-client/client.py ACM0 push /home/tp/prolin-xcb-client/wifiupdate/L /data/app/MAINAPP/Loader


echo presouvame SCR

# Počítadlo pro číslování souborů
counter=1
source_dir="output"
# Procházení všech .scr souborů ve zdrojové složce
for file in "$source_dir"/*.scr; do
    # Kontrola, zda soubor existuje
    if [ ! -e "$file" ]; then
        echo "Žádné .scr soubory nebyly nalezeny ve složce '$source_dir'."
        exit 0
    fi

    # Získání názvu souboru bez cesty
    filename=$(basename "$file")

    # Přesun souboru do cílové složky s novým názvem
    #  cp "$file" "$destination_dir/$new_name"
   echo $counter $file
   echo "$file" "/data/app/MAINAPP/lib/$filename"

  python3 /home/tp/prolin-xcb-client/client.py ACM0 push "$file" "/data/app/MAINAPP/lib/$filename"

    # Zvýšení čítače
    counter=$((counter + 1))
done

echo "Všechny soubory byly přesunuty a přejmenovány."
