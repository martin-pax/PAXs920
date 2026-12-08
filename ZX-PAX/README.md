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
