# PAX Commodore 64 emulator

Port jádra **floooh/chips** (`systems/c64.h`, zlib licence, čisté C) na PAX S920
(Prolin, ARM1136J-S / ARMv6, soft-float, glibc 2.15). Frontend `c64front.c` podle
vzoru `AI/genesis.c` / `AI/demo.c`: `_init()` jako vstup, `/dev/fb` 320×240 RGB565,
`/dev/keypad` vstup.

## Stav
- **Milník 1 (OBRAZ): hotovo na hostu.** C64 bootuje na `READY.`, běžící programy
  se kreslí (self-test naplní obrazovku znakovou sadou). Na PAXu zatím netestováno
  (hlavně rychlost na 400 MHz je otevřená otázka).
- Zvuk: zatím vypnutý (SID tiká, ale bez výstupu na `/dev/dsp`).
- Vstup: keypad → C64 joystick port 2 (6=nahoru, 4=dolu, 2=vlevo, 8=vpravo, 1=palba),
  Enter=RETURN, 0=SPACE, červený X=konec. (Plná klávesnice C64 později — keypad ji nemá.)

## Soubory
- `c64front.c` — frontend + celé jádro (hlavičkové chips, `#define CHIPS_IMPL`).
- `chips/`, `systems/` — stažené jádro floooh/chips (jsDelivr).
- `roms/` — **C64 ROMy** `c64_kernal.bin` (8192), `c64_basic.bin` (8192),
  `c64_char.bin` (4096) — standardní VICE dumpy (901227-03 / 901226-01 / 901225-01).
- `games/` — sem **hry `.prg`** jako `game1.prg` .. `game6.prg` (viz níže). Teď prázdné.
- `tests/selftest.prg` — vestavěný ML smoke test (naplní obrazovku).
- `Makefile` — cross build → `c64.so` (ARMv6, soft-float, `-nostartfiles`).
- `hosttest.sh` — nativní x86 test → `hosttest.png`.
- `runupload.sh` — nahrání na PAX přes SSH (bez USB) nebo ACM.

## Formát her
Podporujeme **`.prg`** (hotové programy):
- `.prg` s load adresou `$0801` = BASIC → automaticky `RUN`.
- jiná load adresa = strojový kód → automaticky `SYS <adresa>`.
- `.d64` / `.t64` / `.crt` **zatím ne** (vyžaduje emulaci 1541 — chips to umí, přidá se později).

## Build
```
make                      # -> c64.so (ARM)
./hosttest.sh 4           # boot na READY., -> hosttest.png
./hosttest.sh 4 tests/selftest.prg   # test běžícího programu
```

## Nahrání na PAX
```
./runupload.sh ssh 192.168.1.54      # přes SSH (bez USB) – klíč ../root-ssh/ssh-keys/pax_ed25519
./runupload.sh acm ACM0              # fallback přes USB serial (client.py)
```
Nahraje `c64.so` do testovacího slotu `lib/PMI80.so` a ROMy+hry do
`/data/app/MAINAPP/c64/`. Na PAXu pak spusť slot PMI80.
(Trvalé zařazení do menu HODINy na 4. stránku se udělá po ověření na zařízení.)
