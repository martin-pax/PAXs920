# Pac-Man (arcade) on PAX S920 — "PaxMan"

The original 1980 Namco **Pac-Man** arcade board emulated on the **PAX S920**
terminal: Z80 CPU, video and WSG sound, drawn straight to the framebuffer and
played on the PIN pad.

This is **PaxMan**, a port of the *PacBox* Pac-Man emulator made by our
friends at [370network](https://github.com/370network) — a friendly
collaboration between two teams hacking the same PAX hardware. Big thanks to
them! (The game greets you with `welcome to paxman | pacbox port by 370network`.)
This folder is the user guide for it.

## What you need

| File on the terminal | What it is |
|----------------------|------------|
| `/data/app/MAINAPP/lib/paxman.so` | the emulator (launched from the clock menu) |
| `/data/app/MAINAPP/pacman/pacman.6e` | program ROM 1/4 |
| `/data/app/MAINAPP/pacman/pacman.6f` | program ROM 2/4 |
| `/data/app/MAINAPP/pacman/pacman.6h` | program ROM 3/4 |
| `/data/app/MAINAPP/pacman/pacman.6j` | program ROM 4/4 |
| `/data/app/MAINAPP/pacman/pacman.5e` | character (tile) graphics |
| `/data/app/MAINAPP/pacman/pacman.5f` | sprite graphics |

Each ROM is exactly **4096 bytes**. They are the ROMs of the original
Namco/Midway *Pac-Man* board (the MAME `pacman` set uses these file names).
The ROMs are copyrighted and are **not** in this repository — use dumps
of a board you own.

## Install

From a PC with the terminal on USB (`client.py` from this project, port `ACM0`):

```bash
python3 client.py ACM0 push paxman.so /data/app/MAINAPP/lib/paxman.so
for f in 5e 5f 6e 6f 6h 6j; do
    python3 client.py ACM0 push pacman.$f /data/app/MAINAPP/pacman/pacman.$f
done
python3 client.py ACM0 ls /data/app/MAINAPP/pacman      # all six, 4096 B each
```

If you install with the **WiFi update** (full version), PaxMan comes along
automatically.

## Start

On the clock home screen ([HODINy-PAX](../HODINy-PAX/)) open the menu, go to
**page 1** and press **2 — PacMan**.

## Controls

| Key on the PIN pad | Action |
|--------------------|--------|
| **yellow** (`<` / clear) | insert a coin |
| **green** (Enter) | start the game (1 player) |
| **2** | up |
| **8** | down |
| **4** | left |
| **6** | right |
| **red** (X / cancel) | quit back to the menu |

That is the complete list. The binary reads exactly these seven keys and
nothing else, so there is no pause and no 2-player start.

A typical game: **yellow** (coin) → **green** (start) → steer with **2 / 8 / 4 / 6**.
Pac-Man keeps going in the last direction until it hits a wall, so press the
next direction slightly before the turn.

## Sound

The sound plays through the built-in speaker (`/dev/snd/dsp`).

## Troubleshooting

* **Black screen / back to menu right away** — check the six ROMs in
  `MAINAPP/pacman/`: names must be lower-case and each file exactly 4096 bytes.
* **Garbled graphics** — `pacman.5e` / `pacman.5f` swapped, or ROMs from a
  different game (e.g. *Ms. Pac-Man* ROMs will not work).
