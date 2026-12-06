# Commodore 64 on PAX S920

Two independent attempts at a Commodore 64 emulator for the **PAX S920** terminal
(ARM1136J‑S / ARMv6, soft‑float, glibc 2.15, 320×240 RGB565 framebuffer).

| Variant | Folder | Core | Status |
|---------|--------|------|--------|
| chips | [`chips/`](chips/) | floooh/chips (`systems/c64.h`) | Picture works on host (boots to `READY.`); not yet verified on device (speed at 400 MHz open). No sound yet. |
| Frodo | [`frodo/`](frodo/) + [`frodo4/`](frodo4/) | Frodo (Apaczer/frodo4) | Builds `emulC64.so`; runs test programs on host. |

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
here so those changes are preserved. Upload with `deploy_c64.sh`.

---

> Only the C64 **system** ROMs needed to boot are included. Game images
> (`.prg`, `.d64`, `.t64`, `.tap`, `.crt`) are **not** in this repository.
