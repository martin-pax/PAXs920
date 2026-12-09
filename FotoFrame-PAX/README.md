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

## User guide — "some Pictures" (image slideshow)

Clock menu ([HODINy-PAX](../HODINy-PAX/)) → **page 1** → **7 — some Pictures**
starts `BMPview.so` (built from [`png2FBFER.c`](png2FBFER.c)). It is a simple
slideshow: it shows five pictures one after another, **2 seconds each**, and
then returns to the clock by itself. There are no keys to press.

The pictures are read from `/data/app/MAINAPP/` under these fixed names, in
this order:

1. `QR320x240.bmp`
2. `tygr2.bmp`
3. `gumacik.bmp`
4. `sindikat.bmp`
5. `karty.bmp`

**Your own pictures:** save them as **24-bit BMP, 320×240** (Windows BMP,
"24-bit colour" in Paint/GIMP), name them as above and upload, e.g.

```bash
python3 client.py ACM0 push mypicture.bmp /data/app/MAINAPP/tygr2.bmp
```

A missing file is simply skipped. Bigger pictures are cut off at 320×240,
smaller ones are drawn in the corner on black.

