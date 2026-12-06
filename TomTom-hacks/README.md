# TomTom hacks

> **Different hardware:** unlike the rest of this repository, these target a
> **TomTom GPS navigation device** (OABI ARM Linux), not the PAX S920. Kept here
> as a sibling retro‑hardware‑hacking project.

A set of small native programs that run on a jailbroken TomTom unit, built with an
OABI toolchain (`oabi.h` / `oabi_libc.c` provide the ABI/libc shims).

| Folder | What it is |
|--------|-----------|
| `hello/` | minimal "hello world" — first proof that custom code runs |
| `probe/` | hardware probe / logging |
| `test2/`, `test3/` | framebuffer + touchscreen tests, with touch calibration (`tscal.txt`) |
| `ttmenu/` | a simple on‑device launcher menu |
| `doom/` | a **doomgeneric** port to the TomTom |

## doom/

`doomgeneric_tomtom.c` is the TomTom platform backend for **doomgeneric**
(https://github.com/ozkl/doomgeneric, commit `e257a09`); `oabi_libc.c` + `Makefile`
build it. The core is not vendored — clone doomgeneric at that commit, apply
[`doomgeneric-tomtom.patch`](doom/doomgeneric-tomtom.patch) and add the TomTom
backend. DOOM WAD files are **not** included — supply your own (the shareware
`doom1.wad` is freely available).

> Compiled binaries and logs from the working folders are excluded; only source
> is kept.
