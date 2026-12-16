# CS retro 8bit — Czechoslovak 8‑bit computers on PAX S920

One launcher, five emulated computers built in Czechoslovakia in the 1980s:

| Computer | CPU | What works |
|----------|-----|-----------|
| **Tesla Ondra SPO 186** | Z80 2 MHz | 5 ROM sets (ViLi 2.7 / 2.5, Tesla V5, BASIC EXP V5, Ondra PLUS), interlaced video, tone generator + **Melodik** (SN76489), joystick, `.tap` tapes, `.bin` programs |
| **Tesla PMD 85** | 8080 2.048 MHz | models **85‑1, 85‑2, 85‑2A, 85‑3**, BASIC‑G ROM modules built in, ROM MEGAmodule (port 6Fh), cassette `.pmd/.ptp`, beeper, colour attributes, CPU slowed by the video circuit like the real machine |
| **Maťo** | 8080 2.048 MHz | ROM *Monitor + BASIC‑G + DEMO* (and *Monitor + games* if built with games), PMD 85 ROM modules (`JOB`), cassette as **WAV** with automatic play, buzzer |
| **ZPA IQ 151** | 8080 2 MHz | monitor, **BASIC 6** / **BASIC G** modules, VIDEO 32 / VIDEO 64, **GRAFIK** module, 8259 interrupts, Intel‑HEX / BIN / HEXBIN programs (multi‑stage loaders work: Hlípa, Město robotů, Boulder Dash, Manic Miner …) |
| **TNS GC** | Z80 | boots **CP/M GC 2.32** (MIC SVS/TPS Slušovice 1988) from 8" SD floppy images, memory mapper, graphics card (text 64×21, 512×256, 128×256 in 16 colours), WD floppy controller with 4 drives |

TNS HC‑08 is planned (shown in the menu as *pripravujeme* = coming soon).

It is the `csretro.so` module, started from the clock menu ([HODINy](../HODINy-PAX/)),
**page 1, key 4** (this key used to start Bad Apple).

---

## User guide

The menus on the device are in Czech; the English meaning is given here.

### Moving around the menus

| Key | Action |
|-----|--------|
| **2 / 8** | up / down |
| **4 / 6** | change a `< … >` value |
| **5** or **green** | select |
| **0** or **yellow** | back |
| **red X** | leave the menu |
| touch | tap a row |

With a USB/Bluetooth keyboard: arrows, Enter/Space = select, Backspace = back, Esc = leave.

### Main menu — `CS RETRO 8BIT`

| Item | Meaning |
|------|---------|
| **Ondra SPO 186 / PMD 85 / Mato / IQ 151 / TNS GC** | open the menu of that computer |
| **TNS HC‑08 (pripravujeme)** | coming soon |
| **Obraz: < … >** | screen orientation: `sirka` landscape (default, picture 1:1), `vyska+klavesnice` portrait with the on-screen keyboard below, and both upside down |
| **Zvuk: < ZAP / VYP >** | sound on / off |
| **Hlasitost: < 0–200 % >** | volume |
| **Konec** | back to the clock |

### Computer menu

| Item | Meaning |
|------|---------|
| **Spustit** | *Start* the computer |
| **ROM / Model / Sestava / Disk A: < … >** | the variant: Ondra ROM set, PMD 85 model, Maťo ROM, IQ 151 configuration, TNS boot disk |
| **Ukazka: …** | *Demo* — start with the built-in program (Ondra: *Ondra mezi balvany*, PMD 85: demo tape, IQ 151: *Hlípa*) |
| **Vybrat program / kazetu** | *Choose a program / tape / disk* from `/data/app/MAINAPP/csretro/<computer>/` or the SD card folder `CSRETRO/<computer>/`, then start |
| **Zpet** | back |

All choices are remembered (`csretro/csretro.cfg`).

### Playing — PIN pad and touch

| Key | Function |
|-----|----------|
| **2 / 8 / 4 / 6** | joystick / cursor directions (they turn with the picture) |
| **5** or **0** | fire |
| **green** | ENTER / EOL / RETURN |
| **yellow** | space |
| **red X** | pause menu |
| **F** | show / hide the on-screen keyboard (landscape) |
| touch | on-screen keyboard of the computer; SHIFT, CTRL, … stay pressed for the next key |

What the directions and fire do on each computer:

| Computer | Directions | Fire |
|----------|-----------|------|
| Ondra | Ondra joystick (port E009) | joystick fire |
| PMD 85 | cursor keys ← → and the up/down keys of the right block | space |
| Maťo | arrow keys | space |
| IQ 151 | cursor keys | space |
| TNS | cursor codes | space |

### Pause menu — `PAUZA`

| Item | Meaning |
|------|---------|
| **Pokracovat** | continue |
| **Obraz** | screen orientation |
| **Klavesnice** | show / hide the on-screen keyboard |
| **Vlozit kazetu / program** | insert a tape, program or disk while running (TNS: into drive **B**) |
| **Ulozit stav / Nahrat stav** | save / load the whole machine to `csretro/save/<computer>.sta` (not for TNS) |
| **Reset** | reset (cold start) |
| **Konec** | back to the computer menu |

The help line at the bottom shows the tape / program state.

### USB or Bluetooth keyboard

Letters, digits and symbols go to the emulated keyboard by position (Maťo and PMD 85 are
QWERTZ: the PC "Y" key is Z). Shift = SHIFT, Ctrl = CTRL / CNT (PMD 85: STOP),
Enter = ENTER/EOL. **Esc** or **F1** opens the pause menu, unless the computer uses that key
(Maťo: Esc = STOP; TNS and PMD 85: F1 is a function key) — **Pause** or **Scroll Lock** always open it.

### Computer notes

**Ondra SPO 186**
- *ViLi*: after start press a key to load from the tape. To type digits hold **0‑9** (on-screen) / right Shift and press the top letter row.
- `.bin` programs (block format `01 addr len data … 02 start`) are loaded 2 s after start and run.
- `.tap` tapes wait in the deck and play while the Ondra switches the tape motor on.

**PMD 85**
- 85‑1: type `BASIC G` + **EOL** to start BASIC from the module. 85‑2 starts BASIC by itself (2A / 3: as their monitor does).
- Tape: insert a `.pmd` / `.ptp` file, type `MGLD 00` (the number of the file), then `JUMP <address>` or `RUN`.
  The built-in demo tape: `MGLD 00`, then `JUMP 3000` draws a bar.
- `.rmm` / `.mrm` = ROM module (MEGAmodule files up to 1 MB).
- Keys: K0–K11 = F1–F12, WRK/C‑D/RCL = `` ` ``/Tab/PgUp, INS/DEL/CLR = Ins/Del/PgDn, STOP = Ctrl.

**Maťo**
- *BASIC‑G + DEMO* boots to `** OS READY **`.
- Tape = **WAV** file (8/16‑bit PCM). Insert it, then type `MGLD <number>` — the tape starts by itself when the monitor reads it and stops at the end.
- PMD 85 ROM module (`.rmm`) starts with `JOB`. A 16 KB `.rom` replaces the machine ROM.

**IQ 151**
- *BASIC 6* (default) and *BASIC G* start BASIC automatically (`READY`). *Monitor* = no module.
- The GRAFIK module is always present (games need it). *BASIC 6 + VIDEO 64* = 64 columns (narrow letters on this screen).
- Programs: `.hex/.ihx` (start = record 03/05 or the EOF address), `.bin`, `.hexbin`. They load 2 s after start.
  Multi-stage loaders (title screens) run on the emulated CPU, as on the real machine.
- **BR** = End key; FA / FB = left / right Alt.

**TNS GC**
- Boots by itself: the boot ROM is answered with `F` (floppy) and `0` (drive A).
- *Disk A* chooses which of the two built-in CP/M GC disks (demo / tests) is in drive A; the other is in drive B.
- Letters are lower case unless SHIFT is held. START = Home, STOP = End, ANO = PgUp, NE = PgDn.
- Your own 8" SD disk images (`.8sd`, 77 tracks × 26 sectors × 128 B = 256 256 B) can be inserted into drive B
  from the pause menu; writes go back to the file. Changes on the built-in disks are lost when you quit.
- No sound (as in the original emulator). The TNS **SC** variant (ITK text video, SC boot ROM) is
  implemented in the core but not offered yet — the SC disks we have belong to a different TNS model.

### Files on the device

| Path | Content |
|------|---------|
| `/data/app/MAINAPP/lib/so/csretro.so` | the emulator (all ROMs inside) |
| `/data/app/MAINAPP/csretro/<ondra|pmd85|mato|iq151|tns>/` | your programs, tapes, disks |
| SD card `CSRETRO/<computer>/` | same on the SD card |
| `/data/app/MAINAPP/csretro/save/` | saved states |
| `/data/app/MAINAPP/csretro.log` | log (frames per second every 5 s) |

---

## Build

Source tree layout used on the build PC (`~/prolin-xcb-client/AI/`):

```
AI/csretro/                 <- this folder
AI/glibc_compat.c           <- see ZX-PAX/current/glibc_compat.c
AI/font8x8_basic.h          <- e.g. PMI-80-PAX/font8x8_basic.h
AI/btstack/port/pax-h4/btinput.h   <- BTstack-PAX/pax-h4/btinput.h
AI/unrealspeccy/3rdparty/zlib/     <- ZX-PAX/core-unrealspeccyp/3rdparty/zlib (inflate for the TNS disks)
```

```
make          # csretro.so for the PAX (arm-linux-gnueabi, ARMv6 soft-float, -nostartfiles, GLIBC_2.4 only)
make host     # cr_host: frontend test on the PC, writes a PPM screenshot
make test     # cr_test: emulator cores only
```

Copy: `python3 client.py ACM0 push csretro.so /data/app/MAINAPP/lib/so/csretro.so`.

### ROMs and games — `cr_roms.c`

`cr_roms.c` holds the ROM images. The one in this repository contains only the **system ROMs**
needed to boot (monitors, BASIC modules, TNS boot ROM and character sets) and the MIT demo tape
of PMD 85. **Games and disk images are left out**: *Ondra mezi balvany*, *Hlípa*, the Maťo games
ROM and the two TNS CP/M disks. Without them the demos are just not available and TNS asks for
a disk. To build the complete module, regenerate the file from the original emulator repositories:

```
python3 tools/gen_roms.py --ondra ondraspo186-main --pmd85 pmd85-main --mato mato-main \
        --iq151 iq151-main --tns TNS-main --games > cr_roms.c
```

### Structure

| File | What |
|------|------|
| `cr_main.c` | frontend: display, PIN pad, touch, USB/BT keyboard, OSS sound, SD card, menus (derived from [SORDM5-PAX](../SORDM5-PAX/) / [ZX-PAX](../ZX-PAX/)) |
| `machine.h` | the interface of one computer (keyboard layout, options, start/frame/video/audio/state/media) |
| `m_ondra.c`, `m_pmd85.c`, `m_mato.c`, `m_iq151.c`, `m_tns.c` | the computers |
| `i8080.c` | Intel 8080 core (from the PMD 85 web emulator) with optional video wait states and an 8259 hook |
| `z80emu.c` | Z80 core by Lin Ke-Fong, extended with an M1 fetch macro and 16-bit port addresses (needed by TNS) |
| `cr_psg.c` | SN76489 sound chip |
| `tools/gen_roms.py` | builds `cr_roms.c` |

## Credits and licences

- Ondra SPO 186, PMD 85, Maťo and IQ 151 are C ports of the web emulators by **Petr Bláha and contributors**
  (MIT, see `licence/LICENSE.*` and `licence/THIRD_PARTY.*` — the ROM images are **not** MIT, they belong to
  their original authors: Tesla, ZPA, Štátny majetok Závadka and the authors of the system software).
- TNS GC is a C port of the Java **TNS emulator** (GPL‑3.0, `licence/LICENSE.tns`). Because `m_tns.c` is
  derived from GPL code, `m_tns.c` is GPL‑3.0 and so is the combined `csretro.so` binary.
- Z80 core: z80emu by Lin Ke-Fong. zlib by Jean-loup Gailly and Mark Adler.
