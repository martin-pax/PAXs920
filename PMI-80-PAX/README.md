# PMI-80 on PAX S920

An emulator of the **Tesla PMI-80** — a Czechoslovak single‑board training
microcomputer from 1982 (Intel 8080A, hex keypad, 9‑digit LED display) — running
on the **PAX S920** terminal.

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
