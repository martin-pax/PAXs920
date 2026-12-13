# JieFeng / paxdevs ports

Experiments based on the **paxdevs** community toolchain for PAX terminals (the
`libpax` SDK and its demos), plus a Game Boy Color emulator port. Mostly other
people's upstream work, cloned and tweaked locally — kept here as **source only**
(build trees, `.so` binaries, `video.frames`, ROMs and archives removed).

| Folder | Upstream | Commit | What it is |
|--------|----------|--------|-----------|
| `paxgbc/` | https://github.com/rhgndf/paxgbc | `1c2976a` | Game Boy Color emulator ported to PAX S920 (libretro core → `libpaxgbc.so`, built via `docker-build.sh`) |
| `paxdemo/` | https://github.com/paxdevs/paxdemo | `d393378` | audio/video demo on top of `libpax` |
| `VHBtest/` | https://github.com/paxdevs/paxdemo | `d393378` | a video‑playback test (paxdemo variant) |

The `libpax` SDK itself (https://github.com/paxdevs/libpax, commit `decd6f9`) is
referenced by the build, not vendored here.

> Game ROMs (`rom.gbc`), the Game Boy boot ROM (`bios.bin`), encoded media
> (`video.frames`, `audio.opus`), prebuilt `.so`s and `paxgbc.zip` are **not**
> included. An older clean copy (`paxgbcOLD`, commit `31b2382`) was omitted as a
> duplicate.

## User guide (paxgbc – the "old" Game Boy Color)

In the clock menu: page 1 → **5 GBC Tetris** (`PAXGBC.so`) or page 2 →
**9 OLD gameboy** (`PAXGBCold.so`). It plays the ROM in
`/data/app/MAINAPP/lib/rom.gbc` (not included). For the newer multi‑system
emulator with a game menu see [GameBoy-PAX](../GameBoy-PAX/).

| PAX key | Game Boy |
|---------|----------|
| **2 / 8 / 4 / 6** | up / down / left / right |
| **3** | A |
| **9** | B |
| **ALPHA** | START |
| **FUNC** | SELECT |
| **red X** | quit |

**paxdemo / VHBtest** play the "Bad Apple!!" video demo – see
[BadApple-PAX](../BadApple-PAX/) for its user guide.
