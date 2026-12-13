# PMI-80 on PAX S920

An emulator of the **Tesla PMI-80** — a Czechoslovak single‑board training
microcomputer from 1982 (Intel 8080A, hex keypad, 9‑digit LED display) — running
on the **PAX S920** terminal.

## What is the PMI-80?

The **PMI-80** (*Personální Mikropočítač*) was a single-board training computer
made by **Tesla Piešťany** in Czechoslovakia from 1982 — the first
Czechoslovak microcomputer. It has an **MHB 8080A** CPU (a Tesla clone of the
Intel 8080) at 1.111 MHz, 1 KB ROM with the monitor program, 1 KB RAM, a
**9-digit red 7-segment LED display** and a **25-key keypad** (hex digits
0–F plus RE, I, EX, R, BR, M, L, S and `=`). Programs were typed in as hex
codes, or loaded from a cassette recorder.

More about the machine and how to program it:

* Wikipedia: <https://en.wikipedia.org/wiki/PMI-80>
* Czech guides with programs by George Blackhead (PDF):
  * *PMI-80 jako informační panel* — basics of the keypad and monitor and a
    "running text" program: <https://sapi.cz/pdf/pmi-80_3.pdf>
  * *Program „Světla" pro mikropočítač PMI-80* — a lights program with an
    explanation: <https://sapi.cz/pdf/pmi-80_1.pdf>
* A hardware replica built from original Tesla parts (Tomáš Pavlovič):
  <https://github.com/TomasPavlovicPavlo/PMI-80>

## User guide (new emulator `pmi80.c`, December 2026)

### Start

Clock menu ([HODINy-PAX](../HODINy-PAX/)) → **page 1** → **6 — emulator PMI-80**.
The screen (portrait) shows the whole PMI-80 board: the 9‑digit LED display and
the original 5×5 keypad. The monitor starts as after a reset and shows
`uPri1-80`.

### Touch keypad

Simply **tap the keys on the screen** – it works exactly like the real
membrane keypad (RE = reset, I = interrupt, EX, R, BR, M, L, S, `=`, 0–F).

### PIN pad keys

| PIN pad | PMI-80 |
|---------|--------|
| **0 … 9** | hex digits 0–9 |
| **yellow** | `EX` (execute) |
| **green** | `=` |
| **FUNC + 0 … 5** | `A` `B` `C` `D` `E` `F` |
| **FUNC + 6 / 7 / 8 / 9** | `R` / `M` / `RE` / `L` |
| **FUNC + yellow** | `I` (interrupt) |
| **FUNC + green** | `S` |
| **red X** | quit |

### Running a program

Programs live in the EPROM socket at address **0400** (a few at **1C00** in RAM):

1. **EX** (yellow)
2. **0 4 0 0** – the start address
3. **=** (green)

`EX 1C00 =` always runs the "running text" demo in RAM (restored on every
reset and program switch).

### Gestures

| Gesture | Action |
|---------|--------|
| **swipe up / down** | next / previous program in the socket (its name is shown big for 1.5 s) |
| **swipe left / right** | next / previous skin |
| tap the header (TESLA PMI‑80) | next skin |
| **tap the TESLA logo** | help screen (short history of the PMI‑80 + controls) |

### Your own programs and skins

* **Programs**: binary files up to 1 KB in `/data/app/MAINAPP/pmi80/roms/` or
  `/mnt/sdcard/pmi80/`. They load at 0400; a file name containing `1C00` or
  `RAM` loads at 1C00. The file name is the program name.
* **Skins**: 24‑bit BMP, 240×320, in `/data/app/MAINAPP/pmi80/skins/` or
  `/mnt/sdcard/pmi80/`. `gen_pmi.py` draws the built‑in olive skin and can make
  others: `python3 gen_pmi.py ferat out.bmp` (red "vampire") or `blue`.

The author's build has eight classic programs built in (COSMOS, TETRIS,
INTENSION, SPOOL, STOPKY, WHOLE EN/SK, MAZE). They are **not** redistributed
here – `pmi_progs.h` in this repository is an empty stub.

## How it works

**New version (`pmi80.c`)**: the old frontend redrew the LED segments into the
framebuffer on every `OUT` of the display multiplex (kHz) and was slow. Now the
`OUT` only stores segments, lit segments are accumulated over a frame (so the
multiplex never shows a blank digit), and the whole screen is drawn from a back
buffer ~50×/s. The keypad matrix (column = display position 0x07–0x0F, rows
0x10/0x20/0x40 active low) is answered on `IN 0xFA`. The skin is pre‑rendered
by `gen_pmi.py` into `pmi_skin.h` (RGB565); the TESLA logo comes from
`tesla_logo.png`. `PMI (puvodni pomaly).c` is the old slow version.

**Old version** – the frontend (`PMI.c`, with `ePMI.c`) uses the same PAX device model as the other
emulators here: a shared library with `_init()` as the entry point, drawing to
`/dev/fb` and reading the PIN pad. The original PMI-80 had a membrane hex keyboard
and LED display; here the keypad maps to the PMI-80 keys and the display/keyboard
are drawn on screen from a bitmap (`img.h`, `screens.h`).

CPU emulation reuses the `z80emu` core (`z80emu.c` + `z80*.h`) also used by the
early ZX build — the 8080 is covered by its instruction set. Built with
`runPMI80.sh` into `ePMI80.so`, pushed to the `PMI80.so` application slot.

## Files

* `PMI.c`, `ePMI.c`, `pax.c/.h` — PAX frontend
* `PMI80_rom.h` — the PMI-80 **monitor ROM** (1 KB) as a C array (system ROM)
* `megaROM2.h`, `megaROM_Andy.h` — bundled PMI-80 programs compiled into the build
* `img.h`, `screens.h` — on‑screen keyboard / display bitmaps
* `z80emu.*`, `z80*.h`, `zxem.*` — Z80/8080 CPU core and shared helpers
* `pmi80.c`, `pmi_skin.h`, `gen_pmi.py`, `pmi_skin_preview.png`, `tesla_logo.png`,
  `font8x8_basic.h`, `pmi_progs.h` (stub) — the new emulator
* `runPMI80.sh` — build + upload (via `client.py`)

---

> The PMI-80 monitor ROM and the small bundled programs are included because the
> build `#include`s them. A separately archived game (*Olympic Winter Games*) is
> **not** included.
