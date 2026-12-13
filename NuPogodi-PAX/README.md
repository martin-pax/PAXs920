# Nu, Pogodi! (Elektronika Game & Watch) on PAX S920

A port of the Soviet **Elektronika IM‑02 "Nu, Pogodi!"** LCD handheld (an
Elektronika clone of Nintendo's Game & Watch *Egg/Mickey Mouse*) to the
**PAX S920** terminal — rendering straight to the Linux framebuffer at
320×240 RGB565.

Two working copies are kept:

* [`nu_pogodi_pax/`](nu_pogodi_pax/) and [`npgd/`](npgd/) — the same port in two
  states (CPU core in `cpu/`, LCD/graphics in `device/`, `linux_main.c` entry
  point, `Makefile` / `prelozit.sh` to build).

## User guide

Start: clock → menu page 2 → **5 Nu Pogodi** (`nupagadi.so`).

| PAX key | Handheld |
|---------|----------|
| **1 … 8** | the eight buttons of the original matrix – the four wolf/basket positions and the game/time buttons (keys 1–4 and 5–8 are the two rows of the key matrix) |
| **green (ENTER)** | toggles the BA input line (used by the game/alarm logic) |
| **ALPHA** | toggles the B input line |
| **FUNC** | quit |

A press is held until the next key, as on the real LCD game the wolf stays in
the last position. The exact meaning of each number follows the original
Elektronika button wiring – try 1–8 to find the four basket positions.

## Build / run

```bash
make            # builds gw_fb
./gw_fb         # renders to /dev/fb (needs access to the framebuffer)
```

Keys map `1..8` to the original button matrix, `Space`/`b` to the BA/B lines.

## Note on the ROM / LCD data

The handheld's MCU ROM and LCD segment artwork live in a large generated header
(`data/o.h`, loaded via `rom.h`). That blob is the game's own content and is
**not included** in this repository — drop your own `o.h` into `data/` (and
`npgd/`) before building. Everything else (the emulator, the framebuffer
rendering and the build scripts) is here.
