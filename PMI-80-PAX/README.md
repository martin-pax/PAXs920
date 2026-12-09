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

## User guide

### Start

Clock menu ([HODINy-PAX](../HODINy-PAX/)) → **page 1** → **6 — emulator PMI-80**.
The screen shows the PMI-80 board with its LED display; the monitor program
starts as on the real machine after a reset.

### Running the built-in demo

A demo program (an LED light effect showing "PMI-80") is already loaded at
address **0400**. Start it the original way — **EX**, address, **=**:

1. **yellow** — `EX` (execute)
2. **0**, **4**, **0**, **0** — the start address `0400`
3. **green** — `=` — confirms and runs the program from address `0x0400`

### Keys

This is a demo build: only the keys needed for the sequence above are wired.

| PIN pad | PMI-80 key |
|---------|-----------|
| **yellow** | `EX` (execute a program) |
| **green** | `=` (confirm) |
| **0** | `0` |
| **4** | `4` |

The other PMI-80 keys (the rest of the hex digits, `M` to edit memory, `R`,
`BR`, …) are not mapped yet, so you cannot type your own programs. There is
no exit key either — restart the terminal to get back to the clock.

## How it works

The frontend (`PMI.c`, with `ePMI.c`) uses the same PAX device model as the other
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
* `runPMI80.sh` — build + upload (via `client.py`)

---

> The PMI-80 monitor ROM and the small bundled programs are included because the
> build `#include`s them. A separately archived game (*Olympic Winter Games*) is
> **not** included.
