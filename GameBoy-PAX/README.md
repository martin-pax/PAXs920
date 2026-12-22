# Game Boy / Color / Advance on PAX S920

A Game Boy, Game Boy Color and Game Boy Advance emulator for the **PAX S920**
payment terminal, built as a small **libretro frontend** that links several
emulator cores into a single native shared library (`gba.so`).

## User guide

One program plays **Game Boy, Game Boy Color and Game Boy Advance** games. It
picks the emulator by the file type: `.gb` / `.gbc` → Game Boy core (gnuboy or
Gambatte, see the menu), `.gba` / `.agb` / `.bin` → GBA core (gpSP).

### Start

Clock menu ([HODINy-PAX](../HODINy-PAX/)) → **page 1** → **5 — GBC Tetris**.
The name is historical — the item opens the whole multi-Game Boy emulator
(`lib/PAXGBC.so`).

### Where to keep the ROMs — use the SD card

**We recommend keeping your games on the SD card**, in the folder **`ROMS/`**
(i.e. `/mnt/sdcard/ROMS/` on the terminal). The internal memory is small
(it also holds all the other apps), GBA games are up to 32 MB each, and on the
card you can add or swap games simply in a PC card reader. The emulator mounts
the card itself and creates `ROMS/` if it is missing; in the game list the card
shows up as **`[SD karta]`**.

The internal folder `/data/app/MAINAPP/lib/roms/` also works (it is the
default folder of the game list) — fine for one or two small games.

Upload over USB instead of a card reader:
`./romsNaSD.sh ~/my-roms` (pushes every file to `/mnt/sdcard/ROMS/`). The card
is mounted only by the apps, so start the emulator once after switching the
terminal on — otherwise the files would land in RAM instead of the card and
disappear.
ROMs are not included in this repository — use dumps of cartridges you own.

### Main menu — `GAME BOY GB/GBC/GBA v0.15-sd`

The on-device menu is in Czech:

| Item on screen | Meaning |
|----------------|---------|
| **Vybrat hru** | *Choose a game* — opens the game list (below). |
| **Obraz: < … >** | *Screen orientation:* `na sirku` = landscape (default), `na vysku` = portrait, `na vysku obracene` = portrait upside down, `na sirku obracene` = landscape upside down. The direction and button keys turn with the picture (see the help lines and the table below). |
| **Zvuk: < ZAP / VYP >** | Sound on / off. |
| **Hlasitost: < 0–200 % >** | Volume, in steps of 10 %. |
| **GB jadro: < gnuboy / Gambatte >** | Which emulator runs `.gb`/`.gbc` games. **gnuboy** (default) is fast and keeps battery saves; **Gambatte** is more accurate — try it if a game shows glitches. GBA games always use gpSP. |
| **Konec** | Quit back to the clock. |

Moving in the menu: **up / down** = the Game Boy d-pad keys of the current
orientation (2/8 in portrait), **left / right** change a `< … >` value,
**A** or **green** selects. **Red X** in the menu quits. The help lines at the
bottom always show the keys for the current orientation. Settings are
remembered in `/data/app/MAINAPP/gba.cfg`.

### Game list

Folders are shown as `[name]`, `..` goes one folder up and `[SD karta]` opens
the card's `ROMS/` folder; on the card, `[PAXfs]` jumps straight back to `lib/roms` in the PAX memory. **A / green** = open the game or folder,
**B** = folder up, **red X** = back to the main menu. The list remembers the
last folder you used.

### Playing — keys

| Game Boy | Landscape (`na sirku`) | Portrait (`na vysku`) |
|----------|------------------------|------------------------|
| d-pad up / down / left / right | **6 / 4 / 2 / 8** | **2 / 8 / 4 / 6** |
| **A** | 1 | 3 |
| **B** | 7 | 1 |
| **L** (GBA) | 3 | 7 |
| **R** (GBA) | 9 | 9 |
| **START** | green | green |
| **SELECT** | F | F |
| pause menu | red X | red X |

**Pause menu `PAUZA`** (red X in a game): **Pokracovat** = continue the game
(red X or B does the same), **Zvuk** sound on / off, **Hlasitost** volume,
**Ukoncit hru** = end the game and go back to the main menu (this also writes the
battery save).

In landscape the PIN pad is turned on its side together with the picture, so
the direction keys follow the screen. With `… obracene` (upside down) they flip
accordingly; the menu help lines always show the exact mapping.

### Saving

* **Game Boy / Color with gnuboy:** battery saves (in-game *SAVE*) are written to
  `/data/app/MAINAPP/lib/roms/<game>.sav` when you leave the game with
  **red X → Ukoncit hru**. Always leave a game this way, not by restarting the terminal.
* **Gambatte and GBA (gpSP):** in-game saves are **not** kept after you quit;
  use passwords where the game has them.

There are no save states (snapshots) in this emulator.

### GBA BIOS

gpSP has a built-in replacement BIOS, so GBA games run without anything else.
If a game needs the original one, put your own `gba_bios.bin` into
`/data/app/MAINAPP/`.

---

## How it works

`gba.c` is a minimal libretro frontend talking directly to the terminal's
devices (framebuffer, OSS sound, PIN pad / touch / USB keyboard — the same device
model as the other PAX emulators in this repo). It hosts **three cores in one
`.so`**, selectable from the on‑screen menu:

| System | Core | Notes |
|--------|------|-------|
| GBA | **gpSP** | the GBA core |
| GB / GBC | **gnuboy** | default — fast, exposed through libretro as `gnub_retro_*` (see `gnuboy_pax.c`) |
| GB / GBC | **Gambatte** | more accurate but slower, `gb_retro_*` |

MagenBoy was also evaluated but turned out **too slow** on the S920's ARM1136
and is not used.

The library is pushed to the `PAXGBCold.so` application slot (menu **page 2,
item 9**) and ROMs are copied to `/data/app/MAINAPP/lib/roms/` — see
`installGBA.sh` (serial link via `client.py`) and `romsNaSD.sh` (ROMs from SD).

## Files in this folder (PAX‑specific only)

* `gba.c` — the PAX libretro frontend (video/sound/input, menu, core switching)
* `gnuboy_pax.c` — gnuboy's platform layer reimplemented behind libretro `gnub_retro_*`
* `gba_compat.c`, `glibc_compat.c` — glibc/ABI shims for the old on‑device GLIBC
* `font8x8_basic.h` — bitmap font for the on‑screen UI
* `Makefile` — links the frontend with the cores into `gba.so`
* `installGBA.sh`, `romsNaSD.sh` — upload scripts
* `*.pre-gnuboy` — earlier version kept for reference (before gnuboy was added)

## Building

The emulator **cores are not vendored here** (they are large upstream trees).
Clone them next to this folder as the `Makefile` expects, at the commits this
port was built against:

| Dir | Upstream | Commit |
|-----|----------|--------|
| `gpsp/` | https://github.com/libretro/gpsp | `5819380` |
| `gnuboy/` | https://github.com/rofl0r/gnuboy | `4c2f6c4` |
| `gambatte/` | https://github.com/libretro/gambatte-libretro | `77f2567` |
| `magenboy/` | https://github.com/alloncm/MagenBoy | `0f8770a` (unused) |

`peterlemon/` (https://github.com/PeterLemon/GBA, `efdb535`) was only used as a
source of GBA test ROMs/demos and is not required.

Cross toolchain `arm-linux-gnueabi-` (ARMv6 soft‑float), then `make`.

> Game ROMs are **not** included in this repository.
