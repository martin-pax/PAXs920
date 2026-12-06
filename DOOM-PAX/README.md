# DOOM on PAX S920

DOOM running on the **PAX S920** terminal.

## `paxDOOM/`

A port of **fbdoom** (a framebuffer DOOM that renders straight to `/dev/fb`, no
X/SDL) with the usual DOOM support pieces (`ipx`, `sersrc`, `sndserv`). Source is
kept here with the PAX‑specific changes applied inline; the compiled `fbdoom`
binary and linker map are excluded. See `README.TXT` for fbdoom's own notes.

## `hrdzavy-zajac/`

"Hrdzavý zajac" (Rusty Rabbit) — a small game that was distributed only as a
prebuilt library (`rustbobby.so` / `rustload.so`) alongside `paxDOOM.so`. No
source was available, so only the launch scripts (`runDOOM.sh`, `runzajac.sh`)
are kept.

---

> **WAD files are not included.** DOOM needs a WAD (`doom1.wad`, `doom.wad`, …) to
> run — the shareware `doom1.wad` is freely available; commercial WADs are not
> redistributable. Drop your own WAD next to the binary before running.
