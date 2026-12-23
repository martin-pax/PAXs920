# Base/dock protokol — reverzování (read-only), noc 22.→23. 12. 2026

Cíl (volba 2): pochopit `OsBaseUpdate` / base-serial protokol **jen čtením**, bez flashování.
Vše z lokálních dumpů, žádný zápis do base, PAX nebyl potřeba.

## Analyzovaná verze
Majoritní verze (9 z 11 dumpů):
- `handset`  md5 `89314de7b30b7854312340c7e2d699c5` (např. `dumps/cdbp/usr/bin/handset`, 47736 B, ARM ELF, stripped)
- `libosal.so` md5 `b916f25670ae7b90dffd1af520191edf` (např. `dumps/komplet27/usr/lib/libosal.so`, 415640 B)
Druhá verze jen v `dumps/experimental`. Live porovnání přes ADB zatím nevyšlo (pull vypršel) — doplnit.

Disassembly: `AI/dock-re/libosal.dis`, `AI/dock-re/handset.dis`.

## Hlavní zjištění: base NEjde přes přímou sériovku z libosal — jde přes **binder IPC**

Řetězec volání:
```
aplikace → libosal OsBase*()  → binder_call (kód = index metody) → démon handset
         → handset obsluha CMD_BASE_* → /dev/ttyAMA3 (raw read/write) → BASE (dock)
```

### libosal strana (binder klient)
- `OsBase*` funkce jsou tenké obaly: zamknou mutex, přes helper `3ab84` získají ukazatel na
  **vtable** (tabulku funkčních pointerů) a nepřímo zavolají metodu (`blx`).
- Helper `3ab84` = **selektor**: podle property **`persist.sys.base.type`** a modelu
  (`s920.d220.q90.q90s.s900…`, rodata 0x4f41a) vybere jednu ze 4 vtable a uloží do globálu `0x6976c`.
- 4 vtable (po 9 pointerech / 0x24 B), v `.data` (file off = vaddr − 0x8000):
  - `0x5f8fc`, `0x5f920`, `0x5f968` = **redukované/stub** drivery (Scan/Connect/Info = NULL)
  - **`0x5f944` = plný sériový driver** (všech 9 metod vyplněno) ← tenhle platí pro dock
- Metody ve vtable `0x5f944` jsou **trampolíny** (jeden `b` skok) na skutečné funkce v `0x3c8f8–0x3cce4`.
- **Index metody == binder transakční kód:**

  | index (offset) | OsBase wrapper | binder kód | trampolína → reálná fce |
  |---|---|---|---|
  | 0 (+0x00) | OsBaseScan     | 0 | 0x3ad84 |
  | 1 (+0x04) | OsBaseConnect  | 1 | 0x3ad40 |
  | 5 (+0x14) | OsBaseOpen     | 5 | 0x3ac90 → `b 0x3c8f8` |
  | 7 (+0x1c) | **OsBaseUpdate** | **7** | 0x3ac7c → `b 0x3cce4` |
  | 8 (+0x20) | OsBaseInfo     | 8 | 0x3ac78 → `b 0x3cbc4` |

  (Update používá offset +0x1c = index 7; ověřeno z wrapperu `OsBaseUpdate` 0x3b558: `ldr r3,[r0,#28]`.)

### OsBaseInfo marshalling (reálná fce 0x3cbc4) — vzor pro ostatní
```
bio_init(out_buf, 1024, 4)
bio_put_uint32(request, key)            // r1 = key (B_BOOT/B_OS/… konstanta)
binder_call(handle, in=request, out=reply, code=8)   // kód 8 = Info
// odpověď:
status = bio_get_uint32(reply)          // 0 = OK
value  = bio_get_string8(reply)         // textová hodnota
strcpy(user_buf, value)                 // s kontrolou délky
```
Tj. request = jen uint32 klíč; reply = uint32 status + string8. Klíče (B_BOOT, B_OS, B_HW, B_SN…)
jsou číselné konstanty posílané jako ten uint32 — dohledat jejich hodnoty (menu „(8) Base → Info“
v patch.c volá OsBaseInfo s konkrétními klíči).

### handset strana (binder služba + reálná sériovka)
- Démon `rt.app.basesupport`, obsluhuje `CMD_BASE_OPEN/CLOSE/CHECK/UPDATE` (ladicí stringy v binárce).
- Otevře `/dev/ttyAMA3`, nastaví přenos (`cfsetispeed`/`cfsetospeed`/`tcsetattr`), raw `read`/`write`/`writev`.
- Stav: `/tmp/posinfo/base_status`, `/sys/devices/platform/misc/base_status/online`.
- Formátovací string: `device: %s, baud: %s, data bits: %s, parity: %s, stop bits: %s, flow control: %s`
  → dohledat skutečné hodnoty (baud atd.) u volání `tcsetattr`.
- PLT: open, read, write, writev, ioctl, tcsetattr, cfseti/ospeed, fopen/fread/fwrite, pthread*.

## Co zbývá (další „levné“ kroky, pořadí podle hodnoty)
1. **handset: najít dispatch** binder služby (switch na transakční kód) a obsluhu **kódu 7 = UPDATE**
   a **8 = INFO**. Kotvy: stringy `CMD_BASE_UPDATE`, `OsBaseUpdate`, `base SN:%s`.
2. Od obsluhy UPDATE dojít k `write()/writev()` na fd od `/dev/ttyAMA3` → vyčíst **rámec**
   (hlavička/STX, délka, cmd, payload, checksum/CRC) a odpovědi z `read()`. To je skutečný wire-protokol.
3. Vyčíst **sériové parametry** (baud/parity…) u `tcsetattr` v handset.
4. Z `patch.c` (menu „(8) Base“) vytáhnout číselné hodnoty klíčů `B_*` pro OsBaseInfo.
5. (až úplně nakonec, a jen read) volitelně odposlech ttyAMA3 na živém zařízení — ale POZOR, aktivní
   base link; nedělat bez dohledu. Statika z handImplsetu je bezpečnější.

## Bezpečnostní rámec
Vše read-only na vlastním vyřazeném HW. Žádný zápis do base, žádné flashování, žádný bypass podpisu.
Riziko (cihla) je až u *zápisu* přes OsBaseUpdate — k tomu nejdeme, jen chápeme protokol.

## WIRE-PROTOKOL na /dev/ttyAMA3 (rozebráno z handset) — KONKRÉTNÍ

Sériová vrstva handsetu (primitiva = OsPort proxy):
- write:  `0xf2f8`  (chyba 7)
- read:   `0xf004`
- read s timeoutem: `0xf058`, `0xf1f0` — `select()` + `ioctl FIONREAD (0x541b)` + `gettimeofday` smyčka

Rámcová transakce: příjem `0xbccc`, odeslání `0xbe9c`, CRC `0xbc90`.

### Formát rámce (potvrzeno z přijímacího automatu 0xbccc)
```
+------+--------+--------+-------------------------+--------+--------+
| STX  | LEN_hi | LEN_lo |  ... tělo (LEN bajtů) ...| CRC_hi | CRC_lo |
| 0x02 |        |        |                         |        |        |
+------+--------+--------+-------------------------+--------+--------+
```
- **STX = 0x02** (hledá se první bajt == 2; pak nastaví mezibajtový timeout 100 ms).
- **LEN = 16-bit big-endian** (bajty [1],[2]). Strop **0x800 (2048)**; víc = rámec zahozen.
- **Celková délka rámce = LEN + 8** (režie 8 B: STX + 2×LEN + 2×CRC = 5 → zbylé ~3 B jsou pole
  uvnitř těla: nejspíš cmd/addr/seq — přesné rozložení dá až stavitel odesílaného rámce 0xbe9c).
- **CRC = CRC-16/CCITT** (init 0x0000), tabulka na file off **0x11542** v handset, big-endian,
  počítá se přes celý rámec kromě posledních 2 B; porovná se s přijatým CRC. Nesouhlas → chyba 2.
- Příjem čte po bajtech s read-timeoutem, při chybě/timeoutu loguje prvních ~6 B a dělá retry.

### Co dořešit (navázání)
1. **Stavitel odesílaného rámce 0xbe9c** → přesná pole v těle (kde je příkazový kód, délka dat, seq).
2. **Obsluhy CMD_BASE_*** (OPEN/CLOSE/CHECK/UPDATE) → který příkazový bajt patří k UPDATE a jaká data
   se posílají (u UPDATE = bloky firmwaru; jen číst, neposílat!).
3. Mapování binder kódu (7=Update, 8=Info, 5=Open, 1=Connect, 0=Scan) → konkrétní CMD_BASE_ rámec.
4. Sériové parametry u `tcsetattr` (0xf5c4 ap.) — baud/parity (string `device/baud/parity…`).
5. CRC tabulku z 0x11542 vyexportovat a ověřit polynom (CCITT 0x1021) porovnáním pár hodnot.

Adresy jsou z `dumps/cdbp/usr/bin/handset` (md5 89314de7…) a `libosal.so` (b916f256…).

## TX rámec — PŘESNÉ rozložení (stavitel 0xbf20, odesílání 0xbe9c)

Globální stav base = struktura na `0x1c6f0`; TX buffer = `0x1bf14`.
`0xbf20(cmd_byte, body_ptr)` sestaví rámec do `0x1bf14`:
```
offset  obsah
 [0]    0x02                 STX
 [1]    LEN_hi               délka payloadu, 16-bit BIG-ENDIAN (= struct+0x2c)
 [2]    LEN_lo
 [3]    SEQ                  sekvenční čítač (= struct+0x854, inkrement každý rámec; odpověď ho vrací)
 [4]    CMD                  příkazový kód (= struct+0x2e, zdroj struct+0x40 z obsluhy příkazu)
 [5]    PARAM                parametr/subkód (= struct+0x2f, zdroj struct+0x44)
 [6..6+LEN-1]  PAYLOAD       (memcpy z body_ptr, LEN bajtů)
 [6+LEN] CRC_hi             CRC-16/CCITT přes buf[0 .. 6+LEN-1]
 [7+LEN] CRC_lo
```
Celková délka = LEN + 8 (STX1 + LEN2 + SEQ1 + CMD1 + PARAM1 + CRC2 = 8). Sedí s RX stranou.
Odesílá `0xbe9c` → write-prim `0xf2f8` (celý buffer `0x1bf14`, délka struct+0x2c).
Odpověď: handset matchuje SEQ odpovědi (byte[3] přijatého rámce) s odeslaným SEQ; nesouhlas/timeout
= chybové kódy 2/22/30 podle stavu.

### Dispatch / stavový automat (0xbfa4)
`switch([struct+0x30])` (stav base), stavy: 1→sestav&pošli (c068), 2,3,20(0x14),22,30,31,32,40,42,
50,51,52 → jednotlivé fáze (open/check/update/…). CMD kód (buf[4]) nastavuje vyšší vrstva
(obsluhy CMD_BASE_OPEN/CLOSE/CHECK/UPDATE) do struct+0x40 → buf[4] ještě před spuštěním automatu.
→ NAVÁZAT: dohledat obsluhu, která pro UPDATE (binder kód 7) nastaví struct+0x40 (= CMD kód UPDATE)
   a jaký payload posílá (bloky firmwaru — JEN ČÍST, neposílat).

### Sériové parametry (/dev/ttyAMA3, fce 0xf5..)
`cfsetispeed/cfsetospeed` konstanty: `0x1004 = B460800`, `0x1007 = B921600` (termios).
Base link tedy jede rychle (460800, příp. 921600 baud), 8N1. `tcsetattr(TCSANOW)`.
(Řetězec „device/baud/parity…“ se stringy 9600/38400/57600/115200 patří spíš jinému/konfig. portu.)

## STAV k 23.12.: rámcový protokol rozebrán kompletně
Rámec STX/LEN(BE)/SEQ/CMD/PARAM/payload/CRC-16-CCITT, baud 460800/921600 8N1, SEQ matching, retry.
Zbývá jen namapovat hodnoty CMD kódů na base příkazy (hlavně UPDATE=binder 7) — čistě čtení dál.

## OPRAVA/DOPLNĚNÍ transportu (23.12.): cbinder přes unix socket, ne kernel binder
- libosal NEEDED: **libcbinder.so** = Prolin IPC knihovna (poskytuje `bio_*`, `binder_call`, `binder_done`).
- handset NElinkuje binder; komunikuje přes **unix socket `/tmp/handset_server`** (stringy: socket,
  ipc_socket_close, /dev/socket/), registrace jako `rt.app.basesupport`.
- Kompletní řetězec:
  ```
  appka → libosal OsBase*(code) → libcbinder (bio_* marshalling, binder_call code=index metody)
        → unix socket /tmp/handset_server → handset dispatch → obsluha CMD_BASE_*
        → stavový automat → rámec na /dev/ttyAMA3 (STX/LEN/SEQ/CMD/PARAM/payload/CRC16, 460800/921600 8N1)
        → BASE (dock)
  ```
- Transakční kód (= index metody vtable: Scan0/Connect1/Open5/Update7/Info8) se posílá v cbinder
  zprávě přes socket; handset ho přečte a vybere obsluhu.

### Poslední otevřený krok (až příště, čistě čtení)
Rozebrat v handsetu socket dispatch (čtení kódu z `/tmp/handset_server`) → která obsluha patří ke
kódu 7 (UPDATE) → jakou hodnotu dá do struct+0x40 (= CMD bajt buf[4]) a jaký payload (bloky FW) posílá.
Pozn.: řetězce v handset jdou přes GOT (ne absolutní VA), takže xref hledat přes GOT offsety /
trasováním dispatche, ne grepem absolutní adresy.

## OPRAVA ROZSAHU (23.12.): libosal má 324 funkcí, ne jen Base/Port/Modem
Dřívější „úplný seznam" platil jen pro base-sériové rodiny. Celé API (úplný výpis: `libosal_exports.txt`):

### Rodiny (počet funkcí)
- **OsPed 68** — PIN pad / šifrování PINu, RSA/SM2 klíče (platební jádro)
- **OsNet 25** — IP/ethernet: GetConfig/SetConfig, StartDhcp/StopDhcp/CheckDhcp (v4 i v6), Route/RouteTable (v4/v6),
  Dns/SetDns/DnsEx, Ping/PingEx/Ping6, AddArp, GetIPv6Addr/SetIPv6Addr, RouteAdvertise6
- **OsPrn 19** — tiskárna
- **OsPicc 18 / OsIcc 8 / OsMsr 8 / OsMifare 2 / sci_* 16** — čtečky karet (bezkontakt/kontakt/magnet/Mifare, SCI smartcard)
- **OsWl 13 / OsWifi 9** — WiFi (Open/Close/Connect/Disconnect/Scan/Cmd/Check/SwitchPower/WpsConnect)
- **OsModem 10** — modem (přes unix socket do handsetu)
- **OsBase 8 / OsPort 6** — dock base + sériové porty (rozebráno výše)
- **OsPpp 3 / OsPppoe 3 / OsPppom 3 / OsSlip 2** — vytáčené/PPPoE/SLIP připojení
- **PanTap 2 (PanTapOpen/PanTapClose)** — PAN/tap ethernet = **ethernet přes dock** (tap-eth)
- **OsScan 5 / OsCamera 5 / OsGps 3** — skener/kamera/GPS
- **OsCrypt/OsRSA/OsRSAKeyGen/OsAES/OsDES/OsSHA/OsVerify** — kryptografie
- **Password*SDCard 3** — zámek SD karty (CMD42)
- **Sys/Power/Sleep/Wakeup/Reboot/Boot/Firmware/Mount/Umount/Install/Uninstall/Timer/Reg/Log/Led/Beep/Kb/...** — systém

### Ethernet
Není „OsEth" rodina; ethernet = kombinace:
- **PanTapOpen / PanTapClose** — tap rozhraní pro **dock ethernet** (odpovídá poznámce „dock ethernet = tap-eth").
- **OsNet*** (25) — konfigurace IP, DHCP, routy, DNS, ping (v4/v6) nad kterýmkoli rozhraním.
- **OsSlip* / OsPpp*** — ethernet/IP po sériové lince (SLIP) nebo vytáčené/PPPoE přes modem.

### USB
Taky není „OsUsb" rodina; USB je přístupné jako **porty/zařízení**:
- `/dev/ttyhost` — USB **host** sériový kanál, `/dev/ttydev` — USB **device/gadget** kanál
- `/dev/hidraw0` — USB **HID** (klávesnice / čtečka kódů), `/dev/tty_barcode`, `/dev/ttygps`
- property **`persist.sys.usbd.mode`** — přepínání host/device režimu USB
- `/sys/class/power_supply/usb/online` — stav napájení z USB
- přístup přes `OsPortOpen` (kanál → cesta) nebo přímo; OTG klávesnice přes hidraw/tty (viz C64/CSretro).

### Mapa portů (/dev) v libosal
`/dev/ttyAMA2`, `/dev/ttyAMA3` (base), `/dev/ttyhost`, `/dev/ttydev`, `/dev/hidraw0`,
`/dev/tty_barcode`, `/dev/ttygps`. OsPortOpen podle čísla kanálu vybere jednu z nich
(kanál 13 = zvláštní/base, rozsah do 16).

### POZN. k detailu parametrů
Plně rozebráno Base/Port/Modem (vstupy/výstupy/transport). Zbylých ~60 rodin = jen vyjmenováno.
Detail parametrů kterékoli další rodiny (např. OsNet pro ethernet) lze dodělat stejným postupem
(disassembly wrapperu → bio_*/args/ioctl). Úplný seznam názvů: `AI/dock-re/libosal_exports.txt`.

## TERMINÁL vs. BASE (dock) — rozdělení + cíl: shell do dock PC

### Co běží v TERMINÁLU (PAX S920, Prolin, máme root)
- Celá libosal, handset démon, WiFi (OsWifi/OsWl), GPS (**OsGps → /dev/ttygps, misc/gps, gpsd = terminál!**),
  USB terminálu (/dev/ttyhost, /dev/ttydev, /dev/hidraw0), tiskárna, čtečky karet, PIN pad, displej, SD.
- /dev/ttyAMA3 = terminálový konec linky k base.

### Co je v BASE / docku (B920) — dosažitelné jen přes linku
- **Sériová linka** (ttyAMA3, protokol STX/LEN/SEQ/CMD/CRC) → CMD_BASE_* (open/close/check + verze/SN),
  CMD_UART_* (tunel na UARTy v docku), CMD_MODEM_* (modem v docku).
- **Ethernet přes dock** (tap-eth): OsBaseOpen přepne base do NET_LINK_TAP(8), terminál pak jede DHCP
  (dockdhcp.sh) a dostane IP na dock LAN. Keeper v patch.so (menu 6) to drží.

### CÍL: počítač v docku
- **Dock = samostatný počítač, IP `192.168.0.11` (z jeho BIOSu → x86 PC).** patch.c komentář to říká.
- patch.so už má `lan_probe()`: po zvednutí tap-eth skenuje 192.168.0.11 na porty
  21/22/**23**/80/443/2323/5555/8080/9100/8000/8888/9999/2121/1234, čte bannery → /tmp/basekeep.scanlog.
- **Postup k telnetu:** (1) terminál v B920 docku, (2) menu (6) dock eth ON (base_keeper: OsBaseOpen+DHCP
  na tap-eth), (3) spustit sken (soubor /tmp/basekeep.scan nebo volba v menu 6), (4) přečíst scanlog →
  který port dock PC nabízí (telnet 23 / ssh 22 / …), (5) připojit se.
- STAV: sken zatím nespuštěn (tap-eth teď není nahozený, scanlog neexistuje). Potřeba: terminál fyzicky
  v ethernetovém docku + nahodit dock eth, pak scan.

## (2) OsBaseUpdate — JE implementovaný (ne stub), ale ke code-exec to nestačí
Reálná fce @0x3cce4: vezme (buf,len), volá prep (3c344), pak **smyčka: po 4096 B** posílá blok
(3c718) s usleep mezi, dokud offset < len, nakonec finalizace (3c42c). Blokový přenos staví
cbinder zprávu (bio_put_uint32 kód + bio_put_uint32 délka, ~32 B kousky) → handset → ttyAMA3.
=> Update kanál do base **existuje a funguje** (stream firmwaru po 4K).

### Proč to NENÍ použitelná cesta k shellu (poctivý strop)
1. **Nemáme žádný base firmware image** — není na disku, PAX ho veřejně nedistribuuje (ověřeno dřív).
   OsBaseUpdate jen *pošle* bajty, které mu dáš; nic ke čtení/dumpu nevrací.
2. **Base image by musel projít validací na straně base** (podpis/secure-boot Prolin). Poslat vlastní
   (nepodepsaný) kód = buď odmítnuto, nebo riziko cihly. Obejít to = vývoj bypassu secure-boot.
3. Reverzování protokolu (tady) = legitimní pochopení. Vyrobit podvržený podepsaný firmware /
   bypass podpisu base = exploit vývoj proti secure-boot — tam nejdu.

=> **Verdikt: vzdálený shell do dock PC přes OsBaseUpdate reálně nejde** (chybí image + stojí podpis).
   Protokol je ale teď kompletně zdokumentovaný, kdyby se někdy objevil oficiální base firmware.

## PŘIPOJENÍ BASE + VLOŽENÍ PAX DO DOCKU — zjištění z živého testu (23.12.2026)

### Detekce nasazení (vložení PAX do base)
- `/sys/devices/platform/misc/base_status/online` = **1** když je PAX fyzicky v docku (spolehlivé, čte kernel).
- `OsOnBase()` (libosal) = 0 když na base; vrací záporný kód když ne. POZOR: hned po bootu / bez
  běžícího base-support vrací chybu i když online=1 (viz níže).

### KLÍČOVÉ: base API nefunguje bez běžícího démona `handset`
- Na našem **hodinovém firmwaru (hodiny přes Loader hijack) démon `/usr/bin/handset` NEBĚŽÍ** —
  normálně ho spouští init jako službu `rt.app.basesupport`. Bez něj **všechna** `OsBase*` volání
  vrací **-1015** (i `OsOnBase`, `OsBaseOpen`), přestože `base_status/online=1`.
- `handset` (43600 B, 0755) jde spustit i bez rootu: `/dev/ttyAMA3` i `/dev/binder` jsou **0666**.
  Náš `baseinfo.so` ho spustí (`execl("/usr/bin/handset",...)`) → vznikne socket `/tmp/handset_server`.
- **ALE i s běžícím handsetem OsBase* dál vrací -1015.** Takže spustit handset nestačí — chybí zbytek
  base-init, co dělá originální platební aplikace: výběr driveru podle property **`persist.sys.base.type`**
  + model (selektor libosal 0x3ab84), případně pořadí Open/Scan/Connect/Check a registrace cbinder služby.
- => Pro živé čtení `OsBaseInfo` na našem firmwaru je potřeba doreplikovat base-init originální app.
  To je otevřený úkol (persist.sys.base.type, sekvence). Na normálním bootu (originální app) by to šlo.

### Chybové kódy OSAL (base), pozorované
- **-1015** = base služba/komunikace nedostupná (handset neběží / base-init neproběhl).
- **-1012** = (dřívější terminál) base open selhal / není na base.
- **-1025** = OsOnBase: není na base.
- **-1006** = OsBaseInfo: base není otevřená (v daném procesu).

### Nástroj baseinfo.so (read-only, náš)
- AI/root-ssh/baseinfo.c: forkne worker, (když neběží) spustí handset, pak ~90 s zkouší
  OsBaseOpen→Check→Info(buf,0x1000) a zapíše XML do /tmp/baseinfo.xml (+ .log). Nic do base nezapisuje.
- Spouští se přes HODINy `autorun.flag` = "so/baseinfo.so" (jednou za boot). Výsledky se tahají přes ADB.

### Shrnutí stavu k 23.12.2026
- Base = Prolin 2.7 B920 (b_os 2.7.7.6268R, b_hw 02-00). Vlastní IP z BIOSu/setupu: 192.168.0.11.
- Síťový sken docku (192.168.0.11) = žádné otevřené porty (Prolin neběží služby) → shell přes síť ne.
- Firmware z base = nelze (protokol nemá dump příkaz).
- OsBaseUpdate = funkční zápisový kanál (4K bloky), ale chybí image + stojí podpis base → ne code-exec.
- Live base info = blokováno base-init (handset spuštěn, ale -1015 přetrvává).
