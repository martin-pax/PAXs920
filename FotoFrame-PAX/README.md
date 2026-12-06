# FotoFrame & framebuffer tools for PAX S920

A grab‑bag of **image / framebuffer utilities** for the **PAX S920** terminal —
turning it into a photo frame and a target for various image formats, plus a
couple of related display toys.

## Tools (all draw to `/dev/fb`, 320×240 RGB565)

* `png2FBFER.c` — PNG → framebuffer
* `svg2frbfr.sh`, `rtygr.sh` — SVG → framebuffer (via rasteriser), e.g. `room.svg`, `data.svg`
* `mikrosoft.c` (+ `mikrosoftOLD.c`) — image display / "photo frame" core
* `fbtest.c`, `fbtestold.c` — framebuffer test patterns
* `tinyterm.c` — a tiny on‑screen terminal (`runterm.sh`)
* `tribarevnakola.c`, `tygrskoro.c` — small graphics demos
* `zxviewer.c` + `zxVIEWER.sh` — a **ZX Spectrum `.scr` screen viewer** (shows the
  classic 256×192 Spectrum screen format on the terminal)

Sample assets kept here are small own bitmaps/SVGs (QR code, logos, `room.svg`,
`data.svg`, a few `.bmp`s).

## Not included

* **`lv_port_linux_frame_buffer/`** — an LVGL framebuffer‑port experiment (huge
  upstream tree with submodules); get LVGL from https://github.com/lvgl/lvgl
* **`output/`** — a large collection of ZX `.scr` screens (third‑party content)
* **`jpegtofb-master/`**, **`PCXT2PAX/`** — other clones/sub‑experiments
* all `.zip` archives and prebuilt `.so` files
