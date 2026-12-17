# CS retro 8bit – Linux / WSL version (SDL2)

> Contributed by ikonko @Sindik.AT. It runs the same emulator cores as [CSRetro-PAX](../CSRetro-PAX/)
> on a Linux PC or on Windows through WSL2.

This is a PC port of the CSRetro-PAX emulator (Ondra SPO 186, PMD 85, Maťo, IQ 151, TNS GC, TNS HC-08, SAPI-1 with network BomberNet).
The seven emulator cores (`m_*.c`, `i8080.c`, `z80emu.c`, `cr_psg.c`, ROMs) are used unchanged, except for one `#ifdef CR_PC` switch for the native resolution (see below).
Only the PAX frontend `cr_main.c` (framebuffer, PIN pad, OSS, touch, BTstack) is replaced by `cr_sdl.c`, which uses SDL2.

## Files added
| File | Purpose |
|---|---|
| `cr_sdl.c` | SDL2 frontend: window and scaling, keyboard, gamepad, mouse on-screen keyboard, audio, menus, file browser, save states |
| `cr_font.h` | 6×12 font for the menus |
| `native-resolution.patch` | native 512-dot output for IQ 151 / TNS GC / HC-08 (applied by `build_linux.sh`) |
| `Makefile.sdl` | build for Linux / WSL (system SDL2 and zlib) |
| `build_linux.sh` | one-step build: installs dependencies, fetches `CSRetro-PAX` from this repository, applies the patch, compiles |

## Build – Linux (Debian/Ubuntu) or WSL2
```sh
sudo apt install build-essential pkg-config libsdl2-dev zlib1g-dev git
chmod +x build_linux.sh && ./build_linux.sh
# or by hand: copy cr_sdl.c, cr_font.h and Makefile.sdl into ../CSRetro-PAX/, then there
patch -p1 -N < ../CSRetro-SDL/native-resolution.patch
make -f Makefile.sdl
```
Fedora: `sudo dnf install gcc make SDL2-devel zlib-devel`. Arch: `sudo pacman -S sdl2 zlib`.

**WSL:** WSL2 with WSLg (Windows 11, or Windows 10 21H2 and later) shows the window and plays sound with no extra setup (`wsl --update` if needed).
If you use plain WSL without WSLg, run an X server such as VcXsrv, `export DISPLAY=$(ip route | awk '/default/{print $3}'):0`, and start with `-m` (no sound).
If you have no audio device, the program keeps running without sound.

## Run
```sh
./csretro                     # launcher menu (same menus as on the PAX)
./csretro pmd85 :demo         # PMD 85, built-in demo tape
./csretro iq151 -o 1 game.hex # IQ 151, configuration 1, load a program
./csretro hc08 tns127.img -s 3 -f
```
Options: `-o N` variant (ROM/model), `-s 1..6` window scale, `-f` fullscreen, `-k` on-screen keyboard, `-m` no sound.

Data folder: `~/.csretro/` (or `$CSRETRO_DIR`), containing `<machine>/` for media (the file browser starts here), `save/<machine>.sta`, and `csretro.cfg`.
The browser can go to any folder. On WSL your Windows drives are under `/mnt/c/…`. You can also drag and drop a file onto the window.

## Native resolution
The window is resized to each computer's own picture size when the computer starts (scale `-s`, default 2×):

| Computer | Native picture (shown 1:1, all lines) | Window at 2× |
|---|---|---|
| Ondra SPO 186 | 320×256 | 640×512 |
| PMD 85 | 288×256 | 576×512 |
| Maťo | 288×256 | 576×512 |
| IQ 151 | 512×256 (VIDEO 64 / GRAFIK) | 1024×512 |
| TNS GC | 512×256 (text 64×21, graphics 512×256 / 128×256) | 1024×512 |
| TNS HC-08 | 512×256 | 1024×512 |
| SAPI-1 | 320×240 | 640×480 |

On the PAX, IQ 151, TNS GC and HC-08 shrink their 512-dot lines to 320. Built with `-DCR_PC` (set in `Makefile.sdl`), they output all 512 dots, so 64-column text is sharp. `native-resolution.patch` shows the change; the PAX build is unaffected.
All lines of every computer are shown (256 lines, not the 240 of the PAX display): nothing is cropped or squeezed.
Scaling is **integer only and the same on both axes**, so every emulated pixel is an exact N×N block. There's no stretching and no aspect correction.
If the window is resized or put in fullscreen, the picture uses the largest whole factor that fits, with a black border around it.
If the chosen scale is too big for the desktop, the next smaller whole factor is used.

## Controls
| Key | Action |
|---|---|
| PC keyboard | emulated keyboard by position (same mapping as the PAX USB keyboard; Maťo/PMD 85 are QWERTZ) |
| Esc / F1 | pause menu, unless the machine uses the key (Maťo: Esc = STOP; PMD 85/TNS: F1) |
| Pause, Scroll Lock, Menu key, Ctrl+Q | pause menu (always) |
| Numpad 8 2 4 6 / 5 0 | joystick or cursor, and fire (like the PAX PIN pad); Numpad Enter = ENTER |
| Gamepad | D-pad and A/B = joystick and fire, X = Enter, Y = space, Start = pause |
| Ctrl+K | show the clickable on-screen keyboard (SHIFT/CTRL stay pressed for the next key) |
| F11 / Alt+Enter | fullscreen |
| Drop file on window | insert tape, program or disk |

Pause menu: continue, keyboard, volume, insert media, save/load state (not for TNS), reset, quit.

## Notes
- The `cr_roms.c` in the repository has system ROMs only. Demos marked "(zadna)" and the TNS CP/M disks need a full `cr_roms.c`; build it with `tools/gen_roms.py --games` as described in the original README.
- Licence: same as the original. Because `m_tns.c` is GPL-3.0, the combined binary is GPL-3.0.
