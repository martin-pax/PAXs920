# Czech RSS reader (+ text browser) and DX cluster for PAX S920

## RSS reader v2 (`rssCesky.c` + `rss_ui.inc` + `browser.inc`)

* Feeds (Czech, English, Polish, Spectristi ZX) downloaded **directly over HTTPS**
  (`https_get.c`: Mbed‑TLS 4, own UDP DNS resolver because `gethostbyname` does not
  work in these static modules, redirects, chunked, gzip/zlib via `puff.c` by Mark
  Adler); the old HTTP proxy is only a fallback.
* Anti‑aliased **DejaVu fonts with Czech/Polish diacritics** (`rssfonts.h`, generated
  by `gen_rssfonts.py`): proportional / fixed, 4 sizes.
* Smooth pixel scrolling with start delay, touch (tap / drag / swipe), settings
  screen (font, size, delay, speed, screensaver), green **Matrix screensaver** when
  paused.
* **Text browser**: open the full article of a news item (green ENTER / tap); HTML →
  text with headings and links ("reader mode" picks the main `<article>`), link
  focus with 4/6, open with 5/ENTER, back with 0 (16‑step history), charset
  conversion (windows‑1250 → UTF‑8 → ISO‑8859‑2).
* Tests: `rss_hosttest.c` (UI on a PC with screenshots), `rss_brtest.c` (opens the
  first article of every feed); on the device a self‑test mode downloads every
  feed + article and writes a log.

Build: `prelozit.sh`. Older versions kept as stored (`rssCesky (…).c`,
`https_get (pred_browser).c`).

## DX cluster

`dxCluster.c` — ham radio DX‑cluster viewer (password redacted).
