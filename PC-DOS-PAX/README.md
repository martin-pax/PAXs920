# PC / DOS on PAX S920

Several attempts at running an x86 PC (DOS, and eventually Windows 3.1) on the
**PAX S920** terminal (ARM1136J‑S / ARMv6, soft‑float, 320×240 RGB565). Each one
is a native frontend (`_init()` entry point, `/dev/fb`, OSS `/dev/snd/dsp`, PIN
pad / touch / USB keyboard) wrapped around a different x86 emulator core.

| Variant | Folder | Core | Target | Status |
|---------|--------|------|--------|--------|
| Faux86 | [`faux86/`](faux86/) | Faux86‑remake | PC XT, 8088/V20, CGA/EGA/VGA, PC speaker + AdLib | runs; *Digger* issue noted |
| tiny386 | [`tiny386/`](tiny386/) | tiny386 | 386/486, VGA, IDE, SB16/AdLib, PS/2 mouse, LPT1 — DOS + Windows 3.1 | **works** (Windows 3.1 with absolute mouse) – user guide below |
| 8086tiny | [`8086tiny/`](8086tiny/) | 8086tiny | 8086, text + VGA | experiments / framebuffer tests |
| DOSBox‑Pure | *(reference only)* | schelling/dosbox-pure | — | evaluated, not ported |

## User guide – 386 / Windows 3.1 (tiny386, `pc386.so`)

Start: clock → menu page 4 → **2 386 WIN 3.1**.

**What you need** (not included): `bios.bin` and `vgabios.bin` from the tiny386
release in `/data/app/MAINAPP/pc386/`, and a hard‑disk image (e.g. DOS +
Windows 3.1) on the SD card in `/mnt/sdcard/PC/` or in `/data/app/MAINAPP/pc386/`. In the file list
`[SD card]` opens the card folder and, on the card, `[PAXfs]` jumps back to `/data/app/MAINAPP/pc386/`.
Pick drive **C:** (and optionally **A:**) in the start screen with the built‑in
file browser (it also lists the XT emulator's images in `/data/app/MAINAPP`).
For an absolute mouse in Windows install the VBADOS driver (VBMOUSE) in the image.

**Inputs – all work at the same time:**

* **Touch screen = mouse**: tap = left click, long press = right click,
  tap and immediately drag = drag with the left button. Two modes: *touchpad*
  (relative) or *direct point*.
* **PIN pad** – key profiles (directions turn with the screen rotation, except
  in *DOS*):

  | Profile | Keys |
  |---------|------|
  | **Mouse** (Windows) | 6/4/2/8 + 1/3/7/9 move the mouse, **5** left button, **0** right button, green = Enter, yellow `<` = Backspace, ALPHA = Esc |
  | **DOS** | digits type digits, green = Enter, `<` = Backspace, ALPHA = Esc |
  | **Arrows** (games) | 6/4/2/8 arrows, 5 Space, 1 Ctrl, 3 Alt, 7 Enter, 9 Y, 0 N |
  | **WinKeys** | 6/4/2/8 arrows, 5 Enter, 1 Alt, 3 Tab, 7 F4, 9 Ctrl, 0 Esc |

  **FUNC** shows the on‑screen keyboard (tap the keys), **red X** opens the
  pause menu.
* **USB‑OTG keyboard / mouse** – keys go straight to the PC; **F12** = pause menu.

**Pause menu** (red X): Continue · View (whole screen 640×480 scaled, or
**ZOOM 1:1** that follows the mouse) · Screen rotation · Touch mode · show/hide
keyboard · Key profile · Key settings (re‑map any key) · Change A: (floppy) ·
Re‑sync mouse · Print screen · Printer mode · Ctrl+Alt+Del · Sound (off, PC
speaker, AdLib, Sound Blaster 16) · Volume · Quit.

**Printer**: anything the PC prints to LPT1 comes out of the PAX thermal printer
(Epson FX / ESC/P emulation; text, rotated or fitted graphics).

The PAX is slow for a 386 (~1 MIPS in games); Windows 3.1 works but is
sluggish – the emulator slows the PC clock instead of letting DOS crash.

## faux86/ — Faux86‑remake port

PAX frontend `pc.cpp` (device model like `AI/genesis.c`) plus `compat/` shims.
The core is upstream **Faux86‑remake**
(https://github.com/ArnoldUK/Faux86-remake, commit `7eea478`) and is *not*
vendored here; the local changes made for the PAX build (`src/Audio.h`,
`src/Timing.cpp`, `src/Video.cpp`, `src/Video.h`) are captured in
[`faux86-pax.patch`](faux86/faux86-pax.patch). Build: clone the upstream at that
commit, apply the patch, then `make` with the PAX frontend. Upload via
`runupload.sh` (pushes `pc.so` to the `PMI80.so` slot; ROMs/disk images go to
`/data/app/MAINAPP/pc/`).

## tiny386/ — tiny386 port

PAX frontend `pc386.c` targeting DOS and Windows 3.1. Core is upstream **tiny386**
(https://github.com/hchunhui/tiny386, commit `1a8f1e0`), not vendored; PAX changes
to `adlib.c`, `i386.c/.h`, `i8042.c/.h`, `pc.c`, `pcspk.c`, `sb16.c`, `vga.c`, `vga.h` are in
[`tiny386-pax.patch`](tiny386/tiny386-pax.patch). Notable changes (2026‑12):

* **absolute mouse for Windows 3.1**: VMware "vmmouse" backdoor (port 0x5658) in the
  CPU core + `pc386.c`, used with the **VBADOS** driver (VBMOUSE.EXE + VBMOUSE.DRV by
  Javier S. Pedro, https://git.javispedro.com/cgit/vbados.git) — the frontend computes
  the cursor position and Windows only receives coordinates (no acceleration, no lost
  packets on the slow ARM); queue keeps only the latest position;
* hardware IRQ whose delivery raised an exception (#PF in Win386) is now delivered to
  the OS like a real CPU instead of aborting the emulator;
* USB OTG and **Bluetooth** keyboard / mouse / gamepad input (`btinput.h`);
* missing disk images are looked up on the SD card. `mkwinimg.sh` builds a bootable
DOS 6.22 + Windows 3.1 disk image from a local directory — **the DOS/Windows
system files and the resulting `.img` images are not included** (Microsoft
copyright); supply your own.

## 8086tiny/ — 8086tiny experiments

Two trees kept as stored: the upstream `8086tiny-master` (David Hedbor /
Adrian Cable's 8086tiny) and the worked‑on `8086tiny-VHB2` with PAX framebuffer
code (`8086paxFB.c`, `fb.c/.h`, `testVGA*.c`, `vga_text.h`) and an ANSI‑to‑printer
experiment. Only source is kept — the BIOS is present as `bios_source/bios.asm`
(assemble it yourself); assembled BIOS blobs and all disk images
(`freedos.img`, `MSDOS.img`, `win31.img`, game images, …) are **excluded**.

## DOSBox‑Pure

An unmodified clone of https://codeberg.org/schelling/dosbox-pure (commit
`9cccfa2`) was evaluated as a possible core but **not ported**, so it is only
referenced here, not included.

---

> No disk images, BIOS binaries, DOS/Windows system files or game images are
> included in this repository — only source, build scripts and the PAX patches.
