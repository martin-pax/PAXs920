// sord_cart_ondra.c - ZASTUPNY SOUBOR: cartridge "Ondra mezi balvany" (Jan Herman / 72ka) zde neni.
// Hra je prilozena k webovemu emulatoru sordm5 (carts/Ondra_mezi_balvany_m5.rom) se svolenim autora,
// ale do tohoto repozitare ji nedavame. Plny soubor vyrobite takto:
//   python3 -c "b=open('carts/Ondra_mezi_balvany_m5.rom','rb').read();print('const unsigned char sord_cart_ondra[%d]={%s};\nconst unsigned sord_cart_ondra_len=%d;'%(len(b),','.join(map(str,b)),len(b)))" > sord_cart_ondra.c
// S timto zastupcem polozka menu "Ondra mezi balvany" spusti jen monitor.
const unsigned char sord_cart_ondra[1] = { 0 };
const unsigned sord_cart_ondra_len = 0;
