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


### User guide

Start: clock → menu page 3 → **4 RSS ctecka**. The screen is in portrait.

**Feed menu** (Czech, English, Polish and ZX news feeds, grouped by headings):

| Key | Action |
|-----|--------|
| **2 / 8** | move up / down |
| **1 / 7** (or **4 / 6**) | page up / down |
| **5** or **green** | open the feed |
| **0** or **red X** | quit |

Touch: tap a feed to open it, drag to scroll. The line *Nastaveni / Settings* at
the top opens the settings screen.

**Reading** (the headlines scroll slowly on their own after a short delay):

| Key | Action |
|-----|--------|
| **2 / 8** | one line back / forward |
| **1 / 7** (or **4 / 6**) | one page back / forward |
| **3 / 9** | smaller / bigger font |
| **5** | pause / resume scrolling |
| **green (ENTER)** | open the **full article** of the item at the top |
| **0** | back to the feed menu |
| **red X** | quit |

Touch: drag = scroll, tap an item = open its article, tap the status bar =
pause, swipe left / right = font size. When paused for a while (1–5 min,
configurable) a green **Matrix** screensaver starts; any key brings the text back.

**Article (text browser)**: headings are yellow, links cyan. **4 / 6** move
between links, **5 / green** opens the selected link, **0** goes back (up to 16
steps), **2 / 8** and **1 / 7** scroll. Tapping a link opens it.

**Settings** (saved in `/data/app/MAINAPP/rss.cfg`): font (proportional /
fixed), size (4 sizes), scroll start delay (2–30 s), scroll speed, Matrix
screensaver (off / 1 / 2 / 5 min). **2 / 8** choose a line, **4 / 6** change
the value, **0** back.

Some sites show only a cookie‑consent page or need JavaScript – those articles
cannot be read in the text browser.

## DX cluster

`dxCluster.c` — ham radio DX‑cluster viewer (password redacted).
