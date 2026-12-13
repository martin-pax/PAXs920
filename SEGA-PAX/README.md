# SEGA Mega Drive / Genesis on PAX S920

A Sega Mega Drive / Genesis emulator for the **PAX S920** terminal, built as a
native frontend (`genesis.c`) around the **PicoDrive** core.

## User guide

Start: clock → menu page 3 → **8 SEGA Genesis**. The picture is rotated 180°
(the author holds the PAX sideways with the keypad on the left).

**Games**: ROMs are **not** included. The emulator finds `game1.md` …
`game6.md` in `/data/app/MAINAPP/`, and `.md` / `.bin` / `.gen` files in
`ROMGENESIS/` on the SD card (mounted automatically). Up to 40 games; the
names come from the ROM headers.

**Menu**: **6 / 4** up / down, **1** or **green** start the game / confirm,
**red X** quit. Below the games:

* *Nastaveni klaves* – key settings: choose an action, confirm, then press the
  new key; also 3‑ or 6‑button pad and *reset to defaults*; red X = back (saved)
* *Zvuk* – sound on / off
* *Hlasitost* – volume 0–200 % (left / right)

Settings are saved in `/data/app/MAINAPP/genesis.cfg`.

**Default keys** (as the PAX is held, rotated):

| Key | Mega Drive |
|-----|-----------|
| **6 / 4 / 2 / 8** | up / down / left / right |
| **1** | A |
| **7** | B |
| **FUNC** | C |
| **3 / 9 / 5** | X / Y / Z (6‑button pad) |
| **green** | START |
| **red X** | back to the menu / quit |

## How it works

`genesis.c` is the PAX frontend (device model like `AI/demo.c`): `_init()` entry
point, draws to `/dev/fb` (320×240 RGB565) — PicoDrive renders straight into the
line buffer via `PicoDrawSetOutBuf()`. Input is read from `/dev/tty0`.

Picture and **sound** (FM + PSG, OSS 32 kHz) both work at full speed; the PAX
keypad only sends short pulses, so every press is held for 8 frames.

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
