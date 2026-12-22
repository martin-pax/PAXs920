# Commodore 64 on PAX S920

Two independent attempts at a Commodore 64 emulator for the **PAX S920** terminal
(ARM1136J‑S / ARMv6, soft‑float, glibc 2.15, 320×240 RGB565 framebuffer).

| Variant | Folder | Core | Status |
|---------|--------|------|--------|
| chips | [`chips/`](chips/) | floooh/chips (`systems/c64.h`) | Picture works on host (boots to `READY.`); not yet verified on device (speed at 400 MHz open). No sound yet. |
| Frodo | [`frodo/`](frodo/) + [`frodo4/`](frodo4/) | Frodo Lite (Apaczer/frodo4) | **Works on the device**: full speed (50 fps), games playable (e.g. Arkanoid). No sound yet. **This is the one in the menu.** |

## User guide (Frodo, `emulC64.so`)

Start: clock → menu page 4 → **6 C64 emulator**. A game menu appears.

**Games**: copy `.prg`, `.d64`, `.t64` or `.tap` files to `/data/app/MAINAPP/c64/`
or to the folder **`C64/`** on the SD card (not included here). The system ROMs are built in.
The menu is a folder browser: **`[SD karta]`** jumps to `C64/` on the card, **`[PAXfs]`** back
to the PAX memory, `[..]` goes up, sub-folders open. The card is mounted by the emulator itself.

| Key | In the menu |
|-----|-------------|
| **6 / 4** | move up / down (the picture is rotated 180°, like the SEGA port) |
| **2 / 8** | page up / down |
| **green (ENTER)** | open a folder, or start the selected game (it loads and RUNs automatically) |
| last line `Klavesnice: …` + ENTER | switch keyboard mode (see below) |
| **red X** | quit |

`BASIC (bez hry)` starts the plain C64 with `READY.`.

**In the game** the PIN pad is joystick port 2:

| Key | Joystick |
|-----|----------|
| **6** | up |
| **4** | down |
| **2** | left |
| **8** | right |
| **1** | fire |
| **red X** | back to the menu |

**Keyboard** (USB‑OTG or Bluetooth): two modes, chosen in the menu –
`PSANI` (typing, default) feeds characters into the C64 keyboard buffer, good
for BASIC; `HRA` (game) drives the C64 key matrix with real key down/up, needed
by games that read the keyboard directly. The emulator makes the input devices
readable automatically when it starts.

Limits: `.d64` / `.t64` loading runs at real C64 speed (can take a while), tape
images load in real time, and there is no sound yet.

## `chips/` — floooh/chips port

Frontend `c64front.c` modelled on `AI/genesis.c` / `AI/demo.c`: `_init()` is the
entry point, draws to `/dev/fb` (320×240 RGB565), reads `/dev/keypad`. The whole
emulator is header‑only (`#define CHIPS_IMPL`), so the core lives in
`chips/` + `systems/` (floooh/chips, zlib licence, vendored). `roms/` holds the
standard C64 system ROMs (`c64_kernal.bin`, `c64_basic.bin`, `c64_char.bin` —
VICE dumps 901227‑03 / 901226‑01 / 901225‑01).

Input: keypad → C64 joystick port 2 (6=up, 4=down, 2=left, 8=right, 1=fire),
Enter=RETURN, 0=SPACE, red X=quit. Full C64 keyboard is a later task (the keypad
has no keys for it). Build/run helpers: `Makefile`, `hosttest.sh`, `runupload.sh`.

## `frodo/` + `frodo4/` — Frodo port

`frodo/` is the PAX‑specific glue (`frontend.cpp`, `Display.cpp`, an SDL shim,
glibc compat) that builds against the **Frodo** core in `frodo4/`. The core is
Apaczer's Frodo (https://github.com/Apaczer/frodo4, commit `59f096d`) **with
local modifications for PAX** (notably `src/C64.cpp`, `src/Display.h`), vendored
here so those changes are preserved. Build with `frodo/build_arm.sh` (ARMv6, static libstdc++,
GLIBC 2.4–2.7 only), upload with `deploy_c64.sh`.

---

> Only the C64 **system** ROMs needed to boot are included. Game images
> (`.prg`, `.d64`, `.t64`, `.tap`, `.crt`) are **not** in this repository.
