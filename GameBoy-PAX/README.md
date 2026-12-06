# Game Boy / Color / Advance on PAX S920

A Game Boy, Game Boy Color and Game Boy Advance emulator for the **PAX S920**
payment terminal, built as a small **libretro frontend** that links several
emulator cores into a single native shared library (`gba.so`).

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
