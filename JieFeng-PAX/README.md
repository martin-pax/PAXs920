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
