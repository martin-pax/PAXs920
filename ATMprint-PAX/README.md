# ATMprint — thermal printer experiments for PAX S920

Code for driving the **PAX S920** terminal's built‑in **thermal printer** —
printing logos, bitmaps and text (with a Czech font), in the style of an ATM /
receipt printout.

## User guide

Clock → menu page 3 → **5 ATM print**. Nothing to press: on start it generates
an ATM‑style receipt replica (bank logo, Czech text) and prints it on the
thermal printer, then returns. Logos are C arrays made from images with
`logo_pythonCOLOR.py` / `logo2bwPRINT.py`.

## Sources

* `ATM.c` (+ `ATMfb.c`, `ATMlcd.c`, `ATMhenry.c`, `ATM(ok).c`) — printer driver
  and variants (framebuffer status UI + print path)
* `logo*.h` — logos converted to C arrays for printing; `logo.svg`, `logo.pbm`
* `logo_pythonCOLOR.py`, `logo2bwPRINT.py` — logo → printer‑bitmap converters
* `fontCZ*.h`, `Cz1font.h`, `font.h`, `FreeSans15pt8b.h` — fonts
* `rssCesky*.c` — the Czech RSS viewer reused here (see also
  [`textCZ-RSS-PAX`](../textCZ-RSS-PAX/))
* `testfb.c`, `runTESTfb.sh`, `prelozit.sh` — test & build

## Not included

* **`iquest/`** — a separate interactive quiz app that lived in this folder,
  bundled with copyrighted music (`.mp3`) and images — excluded
* prebuilt `.so` files (including an unrelated `privesc.so`) and `.zip` archives
