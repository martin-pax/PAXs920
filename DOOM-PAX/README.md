# DOOM on PAX S920

DOOM running on the **PAX S920** terminal.

## User guide

### Start

Clock menu ([HODINy-PAX](../HODINy-PAX/)) → **page 1** → **8 — classic DOOM**.
The game needs the WAD file `/data/app/MAINAPP/doom.wad` (see the note at the
bottom). DOOM is drawn in landscape, so hold the terminal sideways.

### Controls (PIN pad)

| Key | Action |
|-----|--------|
| **4** | walk forward / menu up |
| **6** | walk backward / menu down |
| **8** | turn left |
| **2** | turn right |
| **yellow** | **fire** |
| **green** or **1** | **use** — open doors, press switches |
| **5** | Enter — confirm in the menu |
| **3**, **7** | choose weapon 3 / 7 |
| **F** (FUNC) | open the DOOM menu (Esc) — new game, options, load/save |

There is no strafe or run key on the PIN pad. To leave DOOM, restart the
terminal (the game has no quit key on the PIN pad).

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
