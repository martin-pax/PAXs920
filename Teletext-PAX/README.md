# Teletext viewer for PAX S920

Shows **Czech Television teletext** on the **PAX S920** terminal — now fully on the
device, **without any proxy**.

## v2 (`TELETEXT.c`)

* Page list, subpages and clickable link areas come from
  `https://api-teletext.ceskatelevize.cz/pages` (JSON); each page is fetched as
  `/pages/<NNN[X]>/image.webp` (312×276, **lossless WebP with palette**).
* HTTPS via `../textCZ-RSS-PAX/https_get.c` (Mbed‑TLS 4, own DNS resolver, gzip via
  `puff.c`); WebP decoded on the device with **simplewebp.h** (BSD, derived from
  libwebp — `jebp` cannot decode palette images).
* Controls: 3 digits = page (shown while typing), green ENTER next page, yellow `<`
  previous page / delete digit, ALPHA next subpage, FUNC fit‑to‑screen ↔ 1:1 with
  scrolling, red X exit. Touch: tap a page number inside the teletext to jump to
  it, left/right edge = previous/next page, swipe left/right = previous/next page,
  swipe up/down = next/previous subpage. USB and Bluetooth keyboards work too
  (`btinput.h` from [BTstack-PAX](../BTstack-PAX/)).
* Auto refresh every 60 s; last page and zoom saved in `/data/app/MAINAPP/teletext.cfg`.
* `tt_hosttest.c` — runs the whole UI on a PC (curl instead of HTTPS, scripted
  input, PPM screenshots).

Build/run: `runTELETEXT.sh [push]`.

Older versions kept as stored: `TELETEXT (pred_v2_proxy).c` (proxy converting WebP),
`TELETEXT.c(oldPROX)`, `TELETEXT (ovladani z telnetu).c` (Telnet control).
