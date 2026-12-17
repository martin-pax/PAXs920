# ZX Spectrum on PAX S920

A ZX Spectrum 48K/128K emulator running on the **PAX S920** payment terminal.

The S920 is an ARM payment terminal (ARM1136J‑S, **ARMv6**, soft‑float) with a
320×240 colour LCD, a PIN pad, a resistive touch screen, a USB‑OTG port and a
built‑in thermal printer. The terminal has no official way to run third‑party
software, so the emulator is delivered as a native shared library that is pushed
into an application slot of the stock firmware and launched from the custom
*HODINy* clock front‑end.

There are **two independent generations** of the emulator in this folder. The
second one is the one in use today; the first is kept as a historical snapshot.

---

## User guide

### Start

On the clock home screen ([HODINy-PAX](../HODINy-PAX/)) open the menu, stay on
**page 1** and press **3 — ZX Spectrum**. The emulator opens its main menu.

The on-device menus are in Czech; the English meaning is given below.

### Moving around the menus

| Key | Action |
|-----|--------|
| **2 / 8** | move up / down |
| **4 / 6** | change the value of a `< … >` item (previous / next) |
| **5** or **green** | select / open (on a `< … >` item: next value) |
| **0** or **yellow** | back (one folder up in the game list) |
| **red X** | leave the menu |
| touch | tap a row to choose it |

With an external keyboard: arrows, Enter/Space = select, Backspace = back, Esc = leave.

### Main menu — `ZX SPECTRUM v0.04`

| Item on screen | Meaning |
|----------------|---------|
| **Vybrat hru** | *Choose a game.* File list of `/data/app/MAINAPP/zx/`. Folders are shown as `[name]`; `[SD karta]` opens the folder `ZX/` on the SD card, and in any folder on the card `[PAXfs]` jumps back to `/data/app/MAINAPP/zx/`. Supported files: `.sna .z80 .szx .tap .tzx .csw .trd .scl .fdi .td0 .udi .rzx .zip`. Choose a file with **5/green** to load it. |
| **ZX Basic (bez hry)** | *ZX BASIC (no game).* Starts the bare machine: the 128K start menu, or the `© 1982 Sinclair Research` BASIC screen in 48K mode. |
| **Obraz: < … >** | *Screen orientation:* `vyska+klavesnice` = portrait with the on-screen ZX keyboard under the picture (default), `vyska obracene` = portrait upside down, `sirka` = landscape (full picture, keyboard on demand), `sirka obracene` = landscape upside down. The joystick directions on the PIN pad turn together with the picture. |
| **Model: < 48K / 128K >** | Spectrum model. **128K** (default) has the AY music chip; switch to **48K** for old games that don't like the 128K. |
| **Joystick: < … >** | What the PIN pad directions + fire send to the game: `Kempston` (default), `Sinclair 1` (keys 1–5), `Sinclair 2` (6–0), `Cursor` (5/6/7/8 + 0), `QAOP+mezera` (Q A O P + Space), `QAOP+M` (Q A O P + M). Pick the one the game asks for in its control menu. |
| **Zvuk: < ZAP / VYP >** | Sound on / off. |
| **Hlasitost: < 0–200 % >** | Volume, in steps of 20 %. |
| **Konec** | Quit back to the clock. |

All settings are remembered (`/data/app/MAINAPP/zx/zx.cfg`). The help lines at
the bottom show the keys and `OTG:` — whether an external keyboard is connected.

### Playing

| PIN pad key | ZX Spectrum |
|-------------|-------------|
| **2 / 8 / 4 / 6** | joystick up / down / left / right (type chosen in the menu) |
| **5** or **0** | fire |
| **green** | ENTER |
| **yellow** | SPACE |
| **red X** | pause menu (below) |
| **F** | show / hide the on-screen keyboard (landscape only) |
| **alpha** | print the screen on the thermal printer |

**On-screen keyboard (touch):** all 40 Spectrum keys. CAPS SHIFT and SYMBOL
SHIFT are "sticky": tap one, then the key you want it combined with.

**In BASIC with no game loaded** the directions act as cursor keys
(CAPS SHIFT + 5/6/7/8), so you can move through the 128K start menu and
edit BASIC lines with the PIN pad.

### Pause menu — `PAUZA` (red X during a game)

| Item on screen | Meaning |
|----------------|---------|
| **Pokracovat** | *Continue* the game. |
| **Obraz: < … >** | Screen orientation (as in the main menu). |
| **Klavesnice: ukazat / schovat** | *Keyboard: show / hide* the on-screen keyboard (landscape; in portrait it is always shown). |
| **Kazeta: PLAY / STOP / (neni)** | *Tape:* start / stop the loaded tape (`(neni)` = no tape). Use it for multi-load games that wait for the next part. |
| **Ulozit jako SNA (moje/)** | *Save as SNA* — saves the running machine as a new snapshot `zx/moje/<game>_01.sna`, `_02` … (from BASIC without a game: `prog_01.sna`). Nothing is ever overwritten and the folder `[moje]` is shown in **Vybrat hru**, so this is the way to keep a BASIC program you typed in. In 128K mode the file is a 128K SNA; switch the model to 48K first if you need a classic 48K SNA. |
| **Rychle ulozit stav** | *Quick save* — one snapshot per game in the hidden folder `zx/save/<game>.sna`. |
| **Nahrat stav** | *Load state* — go back to the quick-saved snapshot of this game. |
| **Joystick: < … >** | Joystick type (as in the main menu). |
| **Reset** | Reset the Spectrum. |
| **Tisk obrazovky: < 1:1 / 1,5x / 2x otoceny >** | *Print the screen* on the thermal printer; **4/6** choose the size (1:1, 1.5×, 2× rotated), **5/green** prints. |
| **Konec hry** | *Quit the game* back to the main menu (red X does the same). |

### External keyboard (USB or Bluetooth)

A real keyboard makes BASIC and text adventures much easier. **It has to be
enabled first in the `patch` menu**, otherwise the emulator does not see it:

1. Clock menu → **page 4**, key **3 — ROOT patch/status**.
2. If the status screen does not show the terminal as patched yet: **(1) Patch terminal (root)**.
3. **USB keyboard** (OTG cable): **(5) Connect OTG keyboard** — the `OTG keyb:`
   line turns green.
   **Bluetooth keyboard:** **(6) Bluetooth / Dock** → **(1) Pair new kbd / mouse**
   the first time, later just **(2) Connect / test devices**.
4. Go back (red X) and start the ZX Spectrum. The `OTG:` line in its main menu
   shows the keyboard; it is also picked up when plugged in later.

| PC keyboard | ZX Spectrum |
|-------------|-------------|
| letters, digits, Enter, Space | the same keys |
| Shift | CAPS SHIFT |
| Ctrl / Alt | SYMBOL SHIFT |
| Backspace | DELETE (CAPS SHIFT + 0) |
| arrows + Right Ctrl (or Insert) | joystick + fire |
| Esc / F1 | pause menu |
| PrtSc / F12 | print the screen |

A Bluetooth **gamepad** works too: stick/d-pad = joystick, buttons = fire,
Start = ENTER, Select = pause menu.

### Games

Copy games to `/data/app/MAINAPP/zx/` (see *Install* below), or to the folder
`ZX/` on the SD card and open them via `[SD karta]`. Any sub-folder works too
(e.g. `zx/SNA/` with your own `.sna` programs). Games are not included in
this repository.

To get a saved program to the PC: `python3 client.py ACM0 pull /data/app/MAINAPP/zx/moje/prog_01.sna .`

### Learning the ZX Spectrum

The original Sinclair manuals are online at World of Spectrum:

* **ZX Spectrum 48K** — *Sinclair ZX Spectrum BASIC Programming* (Steven Vickers):
  <https://worldofspectrum.org/ZXBasicManual/>
* **ZX Spectrum 128K** — *ZX Spectrum 128 Introductory Manual*:
  <https://worldofspectrum.org/ZXSpectrum128Manual/>

---

## Generations

| Gen | Folder | Date | Z80 core | Sound | Status |
|-----|--------|------|----------|-------|--------|
| 2 (current) | [`current/`](current/) | Nov 2025 | UnrealSpeccy Portable | AY/beeper, OSS | **Working** — 48K & 128K, tape, snapshots, on‑screen + USB keyboard |
| 1 | [`previous/gen1-zxem/`](previous/gen1-zxem/) | 2023–2024 | `z80emu` (3rd‑party CPU core) | none | Working, no sound, 48K only |
| 1b | [`previous/gen1-printZX/`](previous/gen1-printZX/) | Dec 2023 | `z80emu` | none | Experiment: dumps the Spectrum screen to the terminal's thermal printer |

---

## Generation 2 — current emulator (`current/`)

A frontend (`zx.c`, C) around the **UnrealSpeccy Portable** core
(see [`core-unrealspeccyp/`](core-unrealspeccyp/)). The core is compiled with no
UI/SDL layer; the frontend talks straight to the terminal's devices:

* **Video** — `/dev/fb`, 320×240 RGB565. Portrait by default: the 256×192 ZX
  paper is scaled to 240×180 with border bars, the on‑screen keyboard below it.
  Landscape shows the full frame 1:1 with the keyboard sliding over the lower half.
* **Sound** — `/dev/snd/dsp` (OSS), 32000 Hz mono, AY + beeper.
* **Input (all active at once, merged into the ZX key matrix every frame):**
  * PIN pad `/dev/keypad` — joystick (direction follows screen rotation),
    `5`/`0` = fire, green = ENTER, yellow = SPACE, `X` = quick menu,
    `F` = show/hide keyboard, alpha = print screen.
  * Touch `/dev/tp` — 40‑key on‑screen ZX keyboard; CS/SS behave as sticky shifts.
  * USB keyboard on OTG — `/dev/input/eventN`, hot‑plugged every 2 s. Letters/digits
    map to ZX keys, Shift = Caps Shift, Ctrl/Alt = Symbol Shift, arrows+RightCtrl =
    joystick, Backspace = DELETE, Esc = quick menu.

The build produces `zx.so`, which is pushed to the `zxemu.so` application slot and
appears in *HODINy* on **page 1, key 3 ("ZX Spectrum")**.

### Build

Cross toolchain `arm-linux-gnueabi-` is required. The core is expected one level
up as `core-unrealspeccyp` — the `US` variable in the Makefile points at
`../unrealspeccy`, so either adjust it or symlink:

```sh
cd current
ln -s ../core-unrealspeccyp ../unrealspeccy   # or edit US= in the Makefile
make            # -> zx.so  (ARMv6 soft-float, GLIBC <= 2.15, libstdc++ linked static)
make host       # -> zx_host, a PC build that renders a frame to PPM for testing
```

System ROMs (`sos128`, `sos48`, `service`, `dos513f`) are baked into the binary
as C arrays — `zx_roms.c` is generated from `core-unrealspeccyp/res/rom` by the
Makefile.

### Install onto the terminal

```sh
./runupload.sh [TTY] [all|so|games]      # default: ACM0 all
```

It uses `client.py` (the serial/USB file‑transfer client, in the repo root of the
original project) to push `zx.so` to the `zxemu.so` slot and copy games to
`/data/app/MAINAPP/zx/`. Game snapshots/tapes are **not** included in this
repository — put your own `.sna`/`.tzx`/… files in a local `games/` folder (or on
an SD card) before running the upload script. The previous emulator is backed up
to `zxemu_STARY.so`
on the device (*starý* = old); restore by pushing it back to the same slot. Extra
games can also be read from an SD card folder `ZX/` via the emulator's `[SD card]`
menu entry.

---

## Generation 1 — original emulator (`previous/`)

The first attempt, written directly against the PAX devices (`pax.c`) on top of a
third‑party `z80emu` CPU core. It boots a 48K Spectrum from `zx48.rom`, has a
fixed on‑screen keyboard bitmap (`screens.h`) and **no sound**. It was installed
by overwriting the firmware's `libosal.so` (see `runzxem.sh`).

`gen1-printZX/` is a branch of the same code that adds `printscreen()` — it copies
the Spectrum display memory and sends it to the terminal's thermal printer device.

Both folders are kept **exactly as they were stored on the build machine**,
including the compiled binaries, so they are reference snapshots rather than a
maintained build.

---

## Licences & credits

* **UnrealSpeccy Portable** (`core-unrealspeccyp/`) — © djdron, **GPL‑3.0**.
  Upstream: <https://github.com/djdron/unrealspeccyp>, vendored unmodified at
  commit `94a3b2b`. The empty `3rdparty/wxWidgets` submodule and the `build/`
  directory were removed; `3rdparty/{zlib,minizip,tinyxml2,libpng,json}` are kept
  because the PAX build links against them.
* **z80emu** (generation 1) — third‑party Z80 CPU emulation core.
* The frontend code (`zx.c`, `pax.c`, glue, build/upload scripts) is the
  PAX‑specific part of this project.

ZX Spectrum system ROMs included here (needed to boot the machine) remain the
property of their respective copyright holders and are present only for personal
use on original hardware. **Game snapshots/tapes are intentionally not included.**

## 2026‑12 update

* **Bluetooth keyboard and gamepad** (via `btinput.h` from [BTstack-PAX](../BTstack-PAX/)):
  keyboard behaves like the USB keyboard; gamepad = joystick, buttons = fire,
  Start = ENTER, Select = quick menu.
* In BASIC without a loaded game (including the **128K menu**) the directions send
  cursor keys (CAPS SHIFT + 5/6/7/8) so the 128K menu can be navigated.
