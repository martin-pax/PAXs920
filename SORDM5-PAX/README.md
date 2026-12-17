# SORD M5 on PAX S920

Emulator of the Japanese **SORD M5** home computer (Z80 3.58 MHz, TMS9918A video, SN76489 sound,
Z80 CTC) — popular in Czechoslovakia in the 1980s. It is a C port of the SORD M5 web emulator
(MIT, see `LICENSE.sordm5-js` and `THIRD_PARTY.sordm5-js.md`); the CPU is the z80emu core.

> Contributed by P3T3.

Started from the clock menu ([HODINy](../HODINy-PAX/)), **page 4, key 9** (`lib/so/sordm5.so`).

## User guide

### Main menu — `SORD M5 v0.02`

| Item | Meaning |
|------|---------|
| **Ondra mezi balvany** | start the built-in cartridge *Ondra among the boulders* (only in the full build, see below) |
| **Vybrat cartridge** | choose a cartridge (`.rom .bin .m5`) from `/data/app/MAINAPP/sordm5/` or the SD card folder `SORD/` (`[SD karta]` there, `[PAXfs]` back) |
| **Bez cartridge (monitor)** | start without a cartridge — the monitor only waits, the screen stays black (normal) |
| **Obraz: < … >** | screen orientation: landscape 1:1 (default) or portrait with the on-screen keyboard |
| **Zvuk / Hlasitost** | sound on/off, volume |
| **Konec** | back to the clock |

### Playing

| Key | Function |
|-----|----------|
| **2 / 8 / 4 / 6** | joystick 1 (port $37) |
| **5** or **0** | fire 1 |
| **green** | RETURN |
| **yellow** | SPACE |
| **red X** | pause menu: continue, orientation, keyboard, save / load state (`sordm5/save/<cart>.sta`), reset, quit |
| **F** | show / hide the on-screen keyboard (landscape) |
| touch | SORD keyboard (5 rows); CTL / FNC / SHF stay pressed for the next key |

USB / Bluetooth keyboard: letters and symbols by position, Shift = SHIFT, Ctrl = CTRL,
Tab / Alt = FUNC, arrows = joystick, Right Ctrl / Insert = fire, Esc / F1 = pause menu.

Fire is on bit 4 of port $30 (taken from the MAME SORD M5 driver).

## Build

```
make        # sordm5.so (arm-linux-gnueabi, ARMv6 soft-float)
make host   # sord_host: PC test, PPM screenshot
```

Layout as in [CSRetro-PAX](../CSRetro-PAX/) (`../glibc_compat.c`, `../font8x8_basic.h`,
`../btstack/port/pax-h4/btinput.h`). `sord_rom.c` = SORD monitor ROM (8 KB, © Sord Computer Corporation).

`sord_cart_ondra.c` in this repository is an **empty placeholder**: the game *Ondra mezi balvany*
(Jan Heřman / 72ka, shipped with the web emulator with the author's permission) is not included here.
The comment in that file shows how to rebuild it from `carts/Ondra_mezi_balvany_m5.rom`.
In the PAX WiFi update the module contains the game (the cartridge is built in because older
updaters could not create the new folder `sordm5/`).
