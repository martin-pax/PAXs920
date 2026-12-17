# TI-59 — Texas Instruments TI-59 / TI-58C / TI-58 on PAX S920

The programmable calculator **TI-59** (1977) and its smaller brothers **TI-58C** and **TI-58**,
emulated at the level of the original TMC0501 processor, running the **original TI firmware**.
Everything the real calculator does works: programs (LRN), the 14 *Solid State Software* modules
(Master Library and others), memory partitioning, and the **PC-100C printer** — printed on the
PAX thermal printer.

It is the `ti59.so` module, started from the clock menu ([HODINy](../HODINy-PAX/)), **page 2, key 8**.

---

## User guide

### The screen

The PAX is held upright. At the top is the red LED display of the calculator, below it the
45 keys of the TI-59 keyboard. The yellow text above each key is its **2nd** function
(press **2nd** first, as on the real calculator).

### Keys

| PAX key | TI-59 key |
|---------|-----------|
| **0 – 9** | digits |
| **green** | **=** |
| **yellow** | **R/S** (run / stop a program) |
| **ALPHA** | **2nd** |
| **F (FUNC)** | **CLR** |
| **red X** or a tap on the display | menu |
| touch | any key of the calculator |

### Menu

| Item | Meaning |
|------|---------|
| **Pokracovat** | continue |
| **Model: < TI-59 / TI-58C / TI-58 >** | which calculator (each one keeps its own memory) |
| **Modul: < … >** | the plug-in module: none, Master Library, Applied Statistics, Investment, Surveying, Marine Navigation, Aviation, EE Library, Leisure Library, Business Decisions, Securities Analysis, Agriculture, Math/Utilities, Structural Engineering, RPN Simulator |
| **Tiskarna PC-100C: < ZAP / VYP >** | printer connected (on) / disconnected (off) |
| **TRACE: < ZAP / VYP >** | the TRACE switch of the printer: every operation is printed |
| **Reset (pamet zustane)** | reset, memory and program stay |
| **Vymazat pamet** | clear the program and all memories |
| **Konec** | back to the clock |

Keys in the menu: **2 / 8** move, **4 / 6** change a value, **5** or **green** select, **red X** back.

The program and data memories are saved when you leave
(`/data/app/MAINAPP/ti59/<model>.ram`) and come back next time, like the continuous memory of
the TI-58C. The settings are in `/data/app/MAINAPP/ti59/ti59.cfg`.

### Printing (PC-100C)

1. Menu → **Tiskarna PC-100C: ZAP**. The status line shows `PRN` (or `PRN TRC` with TRACE).
2. **Print the display:** type a number, then **2nd** + **+/-** (*Prt*).
3. **Paper feed:** **2nd** + **.** (*Adv*).
4. **Print every step:** menu → **TRACE: ZAP**, then e.g. `2 + 3 =` prints `2. +`, `3. =`, `5.`
5. **List a program:** write it in **LRN** mode, leave LRN, **RST**, then **2nd** + **=** (*List*).

The printer is emulated at the signal level of the PC-100C (busy times included) and every line is
drawn in the 5×7 font of the PC-100C on the 384-dot thermal head. A line goes to the paper
after a short pause, so the paper comes out a moment after the key press. If you type very fast
with TRACE on, a key may be lost while the printer is busy — exactly as on the original.

---

## Build

Source tree layout used on the build PC (`~/prolin-xcb-client/AI/`):

```
AI/ti59/                    <- this folder
AI/ti59/upstream/calc-u     <- git clone https://github.com/tinue/Calc-U  (tested at 48137ec)
AI/ti59/upstream/ti59-rom   <- git clone https://github.com/tinue/TI-59-ROM (tested at fd1564a)
AI/glibc_compat.c           <- see ZX-PAX/current/glibc_compat.c
AI/font8x8_basic.h          <- e.g. PMI-80-PAX/font8x8_basic.h
```

Only `products/calc-u-59/core` of Calc-U is needed
(`git clone --filter=blob:none --sparse https://github.com/tinue/Calc-U && git -C Calc-U sparse-checkout set products/calc-u-59/core`).

```
make roms     # ti_roms.c from upstream/ti59-rom (calculator ROMs, constant ROMs, 14 modules)
make          # ti59.so for the PAX (arm-linux-gnueabi, static libstdc++, GLIBC_2.4/2.7 only)
make host     # ti_host: test on the PC, writes a PPM screenshot (and ti_printer.bin with TI_PRN=1)
```

Copy: `python3 client.py ACM0 push ti59.so /data/app/MAINAPP/lib/so/ti59.so`.

The ROM images are **not** in this repository (they belong to Texas Instruments); `make roms`
creates `ti_roms.c` from the TI-59-ROM dumps (read by the Datamath Calculator Museum).

### Structure

| File | What |
|------|------|
| `ti59.c` | PAX frontend: LED display, touch keyboard with 2nd legends, PIN pad, menu, memory saving, printer output to `/dev/printer` |
| `ti59_glue.cpp` | C interface over the Calc-U-59 core: key matrix, display segments, speed, RAM restore, and `PaxPrinter` — the PC-100C protocol (print / feed / trace lines) |
| `ti_compat.c` | symbols the old PAX glibc lacks (`__dso_handle`, `__libc_single_threaded`, `pthread_once`) |
| `tools/gen_ti_roms.py` | converts the TI-59-ROM text dumps into `ti_roms.c` |

Notes for the old PAX system: the module is linked with a static libstdc++ and calls the C++
constructors itself (the PAX loader runs only `DT_INIT`, not `.init_array`).

## Credits and licence

- Core: **Calc-U-59** by tinue (<https://github.com/tinue/Calc-U>), GPL-3.0 — cycle-level emulation of
  the TMC0501 and the TI-59 machine; the PC-100C protocol and the printer font follow its `PC100C` code.
- ROM dumps: **TI-59-ROM** (<https://github.com/tinue/TI-59-ROM>), read by the Datamath Calculator Museum.
  The firmware belongs to Texas Instruments.
- Because it is built on GPL-3.0 code, this frontend and `ti59.so` are **GPL-3.0** (see `LICENSE`).
