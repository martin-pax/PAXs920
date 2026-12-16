rm hodiny.so

arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o hodiny.so hodiny.c -nostartfiles -static -lm

# python3 /home/prolin-xcb-client/client.py ACM0 push zxem /data/app/MAINAPP/lib/libosal.so
# python3 /home/prolin-xcb-client/client.py ACM0 push zxemu.so /data/app/MAINAPP/libosal.so
#python3 /home/prolin-xcb-client/client.py ACM0 push privesc.so /data/app/MAINAPP/lib/libosal.so
python3 /home/prolin-xcb-client/client.py ACM0 push playwav.so /data/app/MAINAPP/lib/so/playwav.so
python3 /home/prolin-xcb-client/client.py ACM0 push hodiny.so /data/app/MAINAPP/lib/hodiny.so
python3 /home/prolin-xcb-client/client.py ACM0 push zxemu.so /data/app/MAINAPP/lib/zxemu.so
# python3 /home/prolin-xcb-client/client.py ACM0 push L /data/app/MAINAPP/Loader   # tohle nahraje puvodni Loader
python3 /home/prolin-xcb-client/client.py ACM0 push melogoff.wav /data/app/MAINAPP/tada.wav
python3 /home/prolin-xcb-client/client.py ACM0 push manic.sna /data/app/MAINAPP/manic.sna
python3 /home/prolin-xcb-client/client.py ACM0 push zx48.rom /data/app/MAINAPP/zx48.rom

# exit 1

# PAXBadApple
python3 /home/tp/prolin-xcb-client/client.py ACM0 push libpaxdemo.so /data/app/MAINAPP/lib/BadApple.so
python3 /home/tp/prolin-xcb-client/client.py ACM0 push video.frames /data/app/MAINAPP/lib/video.frames
python3 /home/tp/prolin-xcb-client/client.py ACM0 push audio.opus /data/app/MAINAPP/lib/audio.opus
# PAXGBC
python3 /home/tp/prolin-xcb-client/client.py ACM0 push libpaxgbc.so /data/app/MAINAPP/lib/PAXGBCold.so
python3 /home/tp/prolin-xcb-client/client.py ACM0 push tetris.gbc /data/app/MAINAPP/lib/rom.gbc

# SEGA Genesis (menu: 3. strana, (8) SEGA Genesis) – vlastni slot lib/genesis.so
python3 /home/tp/prolin-xcb-client/client.py ACM0 push /home/tp/prolin-xcb-client/SEGA/genesis.so /data/app/MAINAPP/lib/genesis.so
python3 /home/tp/prolin-xcb-client/client.py ACM0 push /home/tp/prolin-xcb-client/SEGA/genesis.bmp /data/app/MAINAPP/genesis.bmp
python3 /home/tp/prolin-xcb-client/client.py ACM0 push /home/tp/prolin-xcb-client/SEGA/game1.md /data/app/MAINAPP/game1.md
python3 /home/tp/prolin-xcb-client/client.py ACM0 push /home/tp/prolin-xcb-client/SEGA/game2.md /data/app/MAINAPP/game2.md
python3 /home/tp/prolin-xcb-client/client.py ACM0 push /home/tp/prolin-xcb-client/SEGA/game3.md /data/app/MAINAPP/game3.md


# tohle dole prejmenuje Loader na L ...  v L je zaloha puvodniho Loader - novy Loader je script
python3 /home/prolin-xcb-client/client.py ACM0 push L /data/app/MAINAPP/L 
python3 /home/prolin-xcb-client/client.py ACM0 push Loader /data/app/MAINAPP/Loader

echo ------------------
echo nahrajeme TelnetV3 - nejprve musi byt nainstalovan V3 installTelnet3.sh
python3 ../client.py ACM0 push  telnet.so /data/app/MAINAPP/lib/telnet.so


echo ZX SNA ...
#Nahrat vsechny SNA
python3 /home/prolin-xcb-client/client.py ACM0 push /home/tp/prolin-xcb-client/SNA/vrchni2.sna  /data/app/MAINAPP/sna001.sna

#exit 
   cd /home/tp/prolin-xcb-client/SNA
   for i in $( ls *sna ); do
   echo item: $i
	   python3 /home/prolin-xcb-client/client.py ACM0 push /home/tp/prolin-xcb-client/SNA/$i /data/app/MAINAPP/$i
    sleep 3 
   done
   cd /home/tp/prolin-xcb-client/HODINy



# zelene tlacitko je dalsi menu
