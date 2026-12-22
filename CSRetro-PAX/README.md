# CS retro 8bit — Czechoslovak 8‑bit computers on PAX S920

One launcher, seven emulated computers built in Czechoslovakia in the 1980s:

| Computer | CPU | What works |
|----------|-----|-----------|
| **Tesla Ondra SPO 186** | Z80 2 MHz | 5 ROM sets (ViLi 2.7 / 2.5, Tesla V5, BASIC EXP V5, Ondra PLUS), interlaced video, tone generator + **Melodik** (SN76489), joystick, `.tap` tapes, `.bin` programs |
| **Tesla PMD 85** | 8080 2.048 MHz | models **85‑1, 85‑2, 85‑2A, 85‑3**, BASIC‑G ROM modules built in, ROM MEGAmodule (port 6Fh), cassette `.pmd/.ptp`, beeper, colour attributes, CPU slowed by the video circuit like the real machine |
| **Maťo** | 8080 2.048 MHz | ROM *Monitor + BASIC‑G + DEMO* (and *Monitor + games* if built with games), PMD 85 ROM modules (`JOB`), cassette as **WAV** with automatic play, buzzer |
| **ZPA IQ 151** | 8080 2 MHz | monitor, **BASIC 6** / **BASIC G** modules, VIDEO 32 / VIDEO 64, **GRAFIK** module, 8259 interrupts, Intel‑HEX / BIN / HEXBIN programs (multi‑stage loaders work: Hlípa, Město robotů, Boulder Dash, Manic Miner …) |
| **TNS GC** | Z80 | boots **CP/M GC 2.32** (MIC SVS/TPS Slušovice 1988) from 8" SD floppy images, memory mapper, graphics card (text 64×21, 512×256, 128×256 in 16 colours), WD floppy controller with 4 drives |
| **TNS HC‑08** (beta) | Z80 3.072 MHz | boots **TNS‑DOS 2.23** (TurboDOS, JZD Slušovice 1989) from 5.25" 360 KB disks: boot ROM *Zavaděč FWLP v1.2*, 320 KB RAM with the mapper (MAPON, DEFMAP) and the page copy window (PFD), WD2797 with NMI data transfer, Z80 CTC interrupts, 16×8 key matrix, text 64×21, graphics 512×256 and 256×256 in 16 colours, tone generator. `DIR`, **GBASIC 5.3 with graphics** and Manic Miner for HC‑08 run |
| **SAPI‑1** (set V) | Z80 4 MHz | Tesla Eltos SAPI‑1 with the modern cards of the SAPIemu project: JPR‑1V (MikroBIOS + ECMON), RAM‑1V, AND‑1V text 64×20, CGA‑1V colour graphics, ZRD‑1V RAM disk with CP/M, MPH‑1V (8253 timer, Atari joystick, tone of the YM3812) and the **DPI‑1L network card over WiFi**: the game **BomberNet** for 2 players over the internet |

TNS GC and TNS HC‑08 are **different computers** (different boards, ports, disks and system).

A Linux / Windows (WSL) version with an SDL2 window is in [CSRetro-SDL](../CSRetro-SDL/).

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
| **Ondra SPO 186 / PMD 85 / Mato / IQ 151 / TNS GC / TNS HC‑08 (beta) / SAPI‑1 (BomberNet)** | open the menu of that computer |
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
| **Vybrat program / kazetu** | *Choose a program / tape / disk* from `/data/app/MAINAPP/csretro/<computer>/` or the SD card folder `CSRETRO/<computer>/` (shortcut `[SD karta]`; on the card `[PAXfs]` jumps back), then start (TNS GC / HC‑08: the disk goes into drive A and boots) |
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
| tap outside the keyboard (landscape) | keyboard at the bottom → at the top (you see the lower half of the picture, where you type) → hidden → bottom |
| touch | on-screen keyboard of the computer; SHIFT, CTRL, … stay pressed for the next key |

What the directions and fire do on each computer:

| Computer | Directions | Fire |
|----------|-----------|------|
| Ondra | Ondra joystick (port E009) | joystick fire |
| PMD 85 | cursor keys ← → and the up/down keys of the right block | space |
| Maťo | arrow keys | space |
| IQ 151 | cursor keys | space |
| TNS GC | cursor codes | space |
| TNS HC‑08 | cursor keys of the matrix | space |
| SAPI‑1 | Atari joystick of the MPH‑1V card | joystick fire |

### Pause menu — `PAUZA`

| Item | Meaning |
|------|---------|
| **Pokracovat** | continue |
| **Obraz** | screen orientation |
| **Klavesnice** | show / hide the on-screen keyboard |
| **Zvuk: < ZAP / VYP >** | sound on / off (same setting as in the main menu) |
| **Vlozit kazetu / program** | insert a tape, program or disk while running (TNS GC / HC‑08: into drive **B**) |
| **Ulozit stav / Nahrat stav** | save / load the whole machine to `csretro/save/<computer>.sta` (not for TNS GC / HC‑08) |
| **Reset** | reset (cold start) |
| **Konec** | back to the computer menu |

The help line at the bottom shows the tape / program state.

### USB or Bluetooth keyboard

Letters, digits and symbols go to the emulated keyboard by position (Maťo and PMD 85 are
QWERTZ: the PC "Y" key is Z). Shift = SHIFT, Ctrl = CTRL / CNT (PMD 85: STOP),
Enter = ENTER/EOL. **Esc** or **F1** opens the pause menu, unless the computer uses that key
(Maťo: Esc = STOP; TNS and PMD 85: F1 is a function key) — **Pause** or **Scroll Lock** always open it.

**Ondra** has no digit or symbol keys: digits are **0‑9 + Q…P**, symbols are **SYM + key**. The emulator
presses these combinations for you, so the PC keys `1…0` and `! @ # $ % & * ( ) - _ = + , < . > / ? ; : ' " [ ]`
type the right character (US layout). The modifier goes down first and the key 3 frames later — the Ondra
ROM only takes SYM when it is held before the key. Both Shifts are SHIFT; NUMBERS (0‑9) is on the
on-screen keyboard. (`machine.h`: optional `otg_combo()`; used by Ondra, also in CSRetro-SDL.)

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

**TNS HC‑08** (beta)
- Start: *Spustit* boots the system disk `/data/app/MAINAPP/csretro/hc08/tns127.img`, or choose another
  360 KB disk with *Vybrat program* (`.img` / `.p32`: 40 tracks × 2 sides × 9 sectors × 512 B = 368 640 B,
  sectors in the order track, side, sector).
- What you see: *Zavaděč TNS (FWLP) v1.2* → *Floppy 0 zavádí OSBOOT* → *OSBOOT V 2.01* → *TNS‑DOS V2.23 … HC‑08*.
  The system then logs in by itself (`LOGUS;00P`, *Úspěšná operace*) and shows the prompt `0G}`.
  Booting takes about 20 seconds.
- Try: `dir` (list of the disk), `gbasic` (GBASIC 5.3, *32829 Bytes free*), `LOAD "DEMO3"` + `RUN`.
  Unshifted letters are lower case; the system accepts commands in lower case.
  **SHF** (or Shift on a USB/BT keyboard) gives capitals and `" ' < > ? | ~` — on the TNS this layer is a
  key that is held (matrix position 41); the key **`"`** is at the bottom right of the on-screen keyboard.
- **GBASIC graphics** (`MODGR`, `BARVA`, `CLS`, `KURSOR`, `CARA`, `KRUH`, `ZNAK` …) work in a program, not in
  direct mode (as the manual says). `MODGR 0` = 512×256, `MODGR 1` = 256×256 in 16 colours. Colour 0 is the
  default, so start with e.g. `BARVA 15`. GBASIC passes every command to the graphics driver of TNS‑DOS
  (BDOS function 31h), which draws into the video memory.
- **Sound**: the HC‑08 tone generator (port 12h bit 0 = on, the high address byte of the OUT = divider).
  Its input clock is not documented; 125 kHz is used, so the key click is ~900 Hz.
- Games and programs that draw directly into the video memory work, e.g. *Manic Miner* for HC‑08
  (disk with `MANICHC.COM`, type `manichc`, Enter on the title screen starts the game).
- Not yet: the TNS‑NET network (SIO channel A) and the mouse.
- **Demo disk** [`disks/hc08_shuttle.img`](disks/hc08_shuttle.img): the TNS‑DOS 2.23 system disk with GBASIC
  and the *Space Shuttle* drawing (after the HP 9845C demo of 1980, ported to GBASIC by the PAX testers:
  `SHUTL10/11/12.BAS`) and *DEMO3* (3×3 maths curves). Copy it to `CSRETRO/hc08/` on the SD card, start it
  with *Vybrat program*, then `gbasic`, `LOAD "SHUTL12"`, `RUN` (it draws for several minutes, like the
  real machine). The system software on it (TNS‑DOS, GBASIC) is by JZD Slušovice / SVS‑TPS.
- Writes to a disk go back to its file when the system switches to the other drive; do not rely on it yet (beta).

**SAPI‑1** (set V, with BomberNet)
- *Start: BomberNet (CP/M z RAM disku)* boots the ECMON monitor, chooses `3` (CP/M from the RAM disk) and types
  `BOMBNET` by itself, so in about 5 seconds the BomberNet title is on the screen. *Start: ECMON* leaves you in
  the monitor (`3` = CP/M, then `DIR`, …).
- In the BomberNet menu: **2 / 8** select a row, **4 / 6** change it, **yellow** (space) starts / *READY*.
  Bombs: fire. The sound is the tone of channel 0 of the YM3812 (the full OPL2 FM sound is not emulated).
- **Network game over WiFi** (WiFi must be connected):
  1. one player sets **NETWORK: HOST** and presses space → *ROOM XXXX, waiting for players*;
  2. the other sets **NETWORK: JOIN**, presses space, types the four letters of the room code (a double letter
     needs a short pause between the presses) and presses space;
  3. both press space for *READY* and the game starts.
  The other player can be a second PAX, the SAPIemu emulator on a PC, or anything else running BomberNet
  through the same relay (`api.mzpico.com`). The status line shows `Sit: mistnost XXXX` (room), and
  `Sit: chyba N …` when the relay refuses (e.g. `build mismatch` = a different BomberNet version).
- **BomberNet is not included in this repository** — see *Build*. Without it, *Start: BomberNet* says
  *RAM disk s CP/M neni zabudovany* and ECMON still works.

### More software — archive.free8bit.net

The Czech archive **[archive.free8bit.net](https://archive.free8bit.net/)** (Free8bit.net, since 2003) collects
historical software together with the authors' consent to free, non-commercial distribution. It has sections for
**PMD 85**, **IQ 151**, **Ondra** (ViLi and Tesla), **Maťo** and **SAPI-1** (ZPS 1, ZPS 2), and also ZX Spectrum and
Sharp MZ-800. The files are in five zip archives on its *Download* page.

These programs are **not** copied into this repository: the archive's licence (ZOA) allows free non-commercial use
from the archive, but most programs may not be modified and storing them elsewhere needs the author's consent.
Download them from the archive for your own use and copy the files to the SD card:

| Computer | SD card folder | Files that work |
|----------|----------------|-----------------|
| PMD 85 | `CSRETRO/pmd85/` | `.pmd`, `.ptp` tapes, `.rmm` ROM modules |
| IQ 151 | `CSRETRO/iq151/` | `.hex`, `.bin`, `.hexbin` |
| Ondra | `CSRETRO/ondra/` | `.tap`, `.bin` |
| Maťo | `CSRETRO/mato/` | tapes as `.wav`, `.rmm`, 16 KB `.rom` |

Then choose them with *Vybrat program / kazetu* in the computer menu. Please keep the authors' names and licence
files with the programs, as the archive asks.

### Files on the device

| Path | Content |
|------|---------|
| `/data/app/MAINAPP/lib/so/csretro.so` | the emulator (all ROMs inside, SAPI‑1 RAM disk with BomberNet too) |
| `/data/app/MAINAPP/csretro/<ondra|pmd85|mato|iq151|tns|hc08>/` | your programs, tapes, disks (`hc08/tns127.img` = system disk started by *Spustit*) |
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

### SAPI‑1 — `sapi_roms.c`

`sapi_roms.c` holds the JPR‑1V EEPROM (MikroBIOS 3.0 + ECMON) and the AND‑1V character generator from
[SAPIemu](https://github.com/mlukasek/SAPIemu) (tested at `0a6bb96`). The one in this repository has an
**empty RAM disk**; to get CP/M with BomberNet, regenerate it from a SAPIemu clone:

```
git clone https://github.com/mlukasek/SAPIemu
python3 tools/gen_sapi.py SAPIemu --games > sapi_roms.c     # adds media/zrmd-1/bombernet.bin (zlib)
```

### Structure

| File | What |
|------|------|
| `cr_main.c` | frontend: display, PIN pad, touch, USB/BT keyboard, OSS sound, SD card, menus (derived from [SORDM5-PAX](../SORDM5-PAX/) / [ZX-PAX](../ZX-PAX/)) |
| `machine.h` | the interface of one computer (keyboard layout, options, start/frame/video/audio/state/media) |
| `m_ondra.c`, `m_pmd85.c`, `m_mato.c`, `m_iq151.c`, `m_tns.c`, `m_hc08.c` | the computers |
| `m_sapi.c` | SAPI‑1 set V: JPR‑1V, RAM‑1V (MAP), AND‑1V, DSM‑1V serial console, ZRD‑1V RAM disk, CGA‑1V (Bt476 palette with pixel mask), MPH‑1V (8253, interrupts, joystick, YM3812 tone), DPI‑1L network card (Unicard command protocol, NET commands A0h–A9h) |
| `sapi_net.c` | network part of the DPI‑1L: a child process with its own DNS, TCP and WebSocket client talking JSON lines to the BomberNet relay |
| `sapi_roms.c`, `tools/gen_sapi.py` | SAPI‑1 EEPROM and font (and, with `--games`, the RAM disk) |
| `hc08_roms.c` | TNS HC‑08 boot ROM *Zavaděč FWLP v1.2* (4 KB) and character generator (4 KB) |
| `i8080.c` | Intel 8080 core (from the PMD 85 web emulator) with optional video wait states and an 8259 hook |
| `z80emu.c` | Z80 core by Lin Ke-Fong, extended with an M1 fetch macro, an operand fetch hook (`zm.rdop`, HC‑08) and 16-bit port addresses (needed by TNS); `OUTI/OUTD/OTIR/OTDR` put the already decremented B on A8–A15 like a real Z80 |
| `cr_psg.c` | SN76489 sound chip |
| `tools/gen_roms.py` | builds `cr_roms.c` |

### TNS HC‑08 — how the hardware is emulated

There was no working HC‑08 emulator to port (the MAME driver is an unfinished skeleton marked
*not working*), so `m_hc08.c` is written from the documentation and checked against what the
original software does. The findings, each confirmed by the system booting further:

- **Boot ROM**: the second 2 KB chip (FL2) sits at **1000h**, not 0800h — the loader itself copies
  1100h→0900h. `OUT (1Ch)` (ZAVOFF) removes the ROM only after the next instruction (`JP (HL)`).
- **Video**: port 12h (PPI1 port C): bit 2 = text / graphics, bit 1 = second graphics mode, bits 3–6 =
  inverted A15–A18 of the 32 KB video page. Text 64×21 at page + 7580h (attribute even, character odd),
  graphics 512×256 = attribute + bitmap per 8 pixels. Colours GRBI.
- **Mapper**: `OUT (24h)` toggles MAPON (state in bit 7 of `IN (2Ah)`); `OUT (C),A` with C = 20h and
  B = block·32 + set·16 writes the 8 KB block table (data D6–D1 = A18–A13), `IN (29h)` reads it back
  inverted. The set is PPIMAP PC0. The switch takes effect 4 bus cycles later (so `OUT (24h) / EI / RETI`
  returns into the mapped task).
- **Page copy window (PFD)**: `OUT (28h),PA` opens, `IN/OUT (2Ch)` closes. Like the TNS GC port 3Ah:
  a flip‑flop toggles on every bus cycle and is reset by the OUT; after a 3‑cycle delay data cycles go
  to bank AZ = PA0–2 or AC = PA4–7 by its state. This one rule fits every use in TNS‑DOS (`LDIR` right
  after the OUT, `NOP NOP LD (HL),r`, `LD A,n / LD (HL),A`, the console writing attribute + character
  with a `NOP` in between). Instruction fetch in 0000–7FFFh also follows the window — this is why the
  HCVTEST v1 program at 0100h stopped on the real machine.
- **Interrupts**: IM2 from two Z80 CTCs; reading the vector switches the mapper off (unless BLOCKINTA,
  PPIMAP PC1), after the return address is pushed on the task's stack. The WD2797 INTRQ clocks CTC0
  channel 0 (counter, time constant 1). The keyboard scan of the system stops whenever the SIO receive
  bit is set, so the idle network must report "nothing received".
- **Keyboard of TNS‑DOS**: its own table at AB77h, 8 variants per key: +1 while key 41 is held (capitals,
  quotes …; the system flips a flag on both press and release), +2 Ctrl (key 27), +4 key 32.
- **Graphics driver of TNS‑DOS**: BDOS 31h with a command block (07 mode, 16 line, 17 circle …); in the
  256×256 mode the left pixel of a byte is the **low** nibble (the driver uses RRD/RLD).
- **Floppy**: WD2797 at 18h–1Bh, data by NMI on every DRQ (the ISR at 0066h is `INI / RETN`), drive select
  port 14h (bit 1 = drive 0, bit 2 = drive 1).

## Credits and licences

- Ondra SPO 186, PMD 85, Maťo and IQ 151 are C ports of the web emulators by **Petr Bláha and contributors**
  (MIT, see `licence/LICENSE.*` and `licence/THIRD_PARTY.*` — the ROM images are **not** MIT, they belong to
  their original authors: Tesla, ZPA, Štátny majetok Závadka and the authors of the system software).
- TNS GC is a C port of the Java **TNS emulator** (GPL‑3.0, `licence/LICENSE.tns`). Because `m_tns.c` is
  derived from GPL code, `m_tns.c` is GPL‑3.0 and so is the combined `csretro.so` binary.
- TNS HC‑08 (`m_hc08.c`) is new code for this project. Hardware knowledge comes from the *Návod k obsluze
  mikropočítače TNS‑HC* (1989), the schematics at sapi.cz, Martin Hinner's TNS HC‑08 page, the notes and
  boot ROM disassembly in the MAME `tnshc08` skeleton (Miodrag Milanovic, Ikon) and our own tests on a real
  HC‑08 (HCVTEST, MAPTEST, TNSGRAF, Manic Miner). The boot ROM and character generator belong to JZD
  Slušovice. The only disk included is the demo disk `disks/hc08_shuttle.img` (TNS‑DOS 2.23 with GBASIC and
  the testers' demos).
- SAPI‑1 (`m_sapi.c`, `sapi_net.c`) is written for this project after the **SAPIemu** emulator and its
  documentation by **Martin Lukášek** (<https://github.com/mlukasek/SAPIemu>, GPL‑3.0); `sapi_roms.c` contains
  its EEPROM and font, so these files are GPL‑3.0. **BomberNet** (SAPI version by Martin Lukášek, game core
  and the network relay by **Michal Matyáš / MZPico**, after Bomberman by Hudson Soft) is not included.
  SAPI‑1 itself was made by Tesla Eltos.
- Z80 core: z80emu by Lin Ke-Fong. zlib by Jean-loup Gailly and Mark Adler.
