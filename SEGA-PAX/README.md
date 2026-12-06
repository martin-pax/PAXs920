# SEGA Mega Drive / Genesis on PAX S920

A Sega Mega Drive / Genesis emulator for the **PAX S920** terminal, built as a
native frontend (`genesis.c`) around the **PicoDrive** core.

## How it works

`genesis.c` is the PAX frontend (device model like `AI/demo.c`): `_init()` entry
point, draws to `/dev/fb` (320×240 RGB565) — PicoDrive renders straight into the
line buffer via `PicoDrawSetOutBuf()`. Input is read from `/dev/tty0`.

**Milestone 1 is picture**; sound is still disabled (`PicoIn.opt` without FM/PSG).

The emulator is launched from the *HODINy* clock menu — **page 3, item 8
("SEGA Genesis")** — from the `genesis.so` slot. The selection menu uses
`genesis.bmp` as its background; the emulator reads game titles from the ROM
headers and auto‑discovers `game1.md … game6.md` in `/data/app/MAINAPP/`.

## Files

* `genesis.c` — PAX PicoDrive frontend
* `Makefile` — links the frontend with the PicoDrive core + zlib into `genesis.so`
* `glibc_compat.c`, `font8x8_basic.h` — ABI shim and UI font
* `rungenesis.sh` — host test run
* `installSEGA.sh`, `runupload.sh` — upload to the terminal (via `client.py`)
* `genesis.bmp` — selection‑menu background

## Building

The **PicoDrive core is not vendored** here (large tree with its own submodules).
Clone it as the `Makefile` expects, at the commit this port was built against:

* `picodrive/` — https://github.com/notaz/picodrive, commit `26ecb2b6`
  (used unmodified)

Cross toolchain `arm-linux-gnueabi-` (ARMv6 soft‑float), then `make`.

---

> Game ROMs (`.md`, `.bin`, …) are **not** included. `installSEGA.sh` expects you
> to provide your own `game1.md … game6.md`.
