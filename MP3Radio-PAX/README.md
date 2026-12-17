# pax_mp3radio — internet radio for PAX S920

Internet MP3 radio for the **PAX S920** terminal: fetches a stream, decodes MP3
with the single‑header **minimp3** (public domain), resamples to stereo 32000 Hz
with a fast fixed‑point resampler and plays through OSS, with a skinned on‑screen
display.

## User guide – internet radio

Start: clock → menu page 2 → **8 MP3 online radio**. It connects to one fixed
station (`HOST`/`PORT`/`PATH` at the top of `pax_mp3radio.c`, a Polish Radio
Kraków stream) and plays it.

| Key | Action |
|-----|--------|
| **3** | volume up (5 % steps, up to 200 %) |
| **9** | volume down |
| **0** or **1** | quit |

To change the station edit the three `#define`s and rebuild with `prelozit.sh`.

## Winamp 2 player (`winamp2.c`) – current

A local MP3 player that looks like the classic **Winamp 2**: it loads real
Winamp 2 skins (`.wsz`) at run time, has a playlist, a 19‑band spectrum
analyser, volume, seek, shuffle and repeat, and works in **portrait** (default)
or **landscape**.

### User guide

Start: clock → menu page 3 → **2 WINAMP**.

**Where it looks for music** (MP3): `/mnt/sdcard/mp3/` (and sub‑folders; the SD
card must already be mounted, e.g. from the patch menu), `/data/app/MAINAPP/mp3/`
and `/data/app/MAINAPP/rockbox/`.

**Skins**: any classic Winamp 2 `.wsz` file in `/mnt/sdcard/winamp/`,
`/data/app/MAINAPP/winamp/` or next to `winamp.so`. Without a skin a simple
built‑in look is used. (Skins are not included in this repository — get them
e.g. from the Winamp Skin Museum.)

| Key | Action |
|-----|--------|
| **green (ENTER)** | play the selected track |
| **5** | pause / resume |
| **0** | stop |
| **4 / 6** | previous / next track (4 restarts the track if > 3 s played) |
| **2 / 8** | move the playlist selection up / down |
| **1 / 3** | volume down / up |
| **7 / 9** | seek back / forward 10 s |
| **yellow** | shuffle on / off |
| **ALPHA** | portrait ↔ landscape |
| **F (FUNC)** | next skin |
| **red X** | quit |

Touch: the Winamp buttons, the position bar, the volume slider and the
playlist lines all work; tap the title bar to rotate; repeat is touch‑only.
Settings (volume, shuffle, repeat, selected track, orientation, skin) are
saved in `/data/app/MAINAPP/winamp.cfg`.

### Internet radio in Winamp

The first lines of the playlist are **internet radio stations** (14 presets: ČRo Radiožurnál,
Dvojka, Vltava, Jazz, Radio Wave, Evropa 2, Frekvence 1, Radio Beat, Kiss, Signál rádio, Rádio Vlna (SK),
MDR Sachsen (DE), Life Radio (AT), Radio PLUS Kraków (PL)).
Select one and press **green** — it buffers a few seconds and plays; the title of the song
(ICY *StreamTitle*) is shown in the Winamp title line. **4 / 6** switch stations like tracks.

- The station list is `/data/app/MAINAPP/winamp/radio.txt`, one station per line as
  `Name|URL` (`#` = comment). It is created with the default list on the first start; edit it to add
  your own stations (MP3 streams over http or https).
- A separate process downloads the stream (direct HTTPS with mbedTLS, as in the RSS reader),
  strips the ICY metadata and keeps up to ~30 s in `/tmp/radio/`; the player reads from there, so
  drawing and network never interrupt the sound. If the connection drops, it reconnects by itself.
- Build: `winamp2RUN.sh` links `../textCZ/https_get.c` (web_stream_* functions) and mbedTLS.

The old standalone radio (`pax_mp3radio.c`, one fixed station) is kept below for reference; it is
no longer in the clock menu.

### How it works

* Decoder: **libmad** 0.15.1b (GPL, vendored in `libmad/`) built with
  `FPM_ARM` + the ARM assembler IMDCT – the PAX has no FPU, and the float
  `minimp3` could not keep up with 320 kbit/s.
* Linear fixed‑point resampler to 32 kHz stereo → OSS `/dev/snd/dsp`.
  Sound runs in a forked process so drawing never starves the audio.
* Skin sprite coordinates follow [Webamp](https://github.com/captbaritone/webamp) (MIT).
* Build: `./winamp2RUN.sh [push]` → `lib/so/winamp.so`. The `winamp2 (pred_*).c`
  files are earlier versions (before libmad, logging, portrait mode, fork, …);
  `winamp.c` / `winamp (*).c` are the first prototypes.

## Sources

* `pax_mp3radio.c` — the player (plus several kept earlier versions:
  `(hraje).c`, `(jen hraje ale super).c`, `pokus_mp3radio_final.c`, …)
* `radiodisplay.c`, `signal_mp3radio.c`, `digiytal_hodiny.c` — display / signal /
  clock helpers
* `minimp3.h`, `minimp3_ex.h` — public‑domain MP3 decoder
* `font*.h` — bitmap fonts (incl. Czech, Spleen 8×16)
* `skin/`, `skin_raw/` — UI skin images
* `imacovert.py` — image → skin converter
* `prelozit.sh` — build

## Not included

* **`mbedtls/`** — the TLS library used for HTTPS streams is a large upstream
  tree and is not vendored; fetch it from https://github.com/Mbed-TLS/mbedtls.
* **`PAXFLIX/`** — a separate video‑streaming sub‑experiment (`paxflix`, its own
  git repo) that lived in this folder; not included here.
* Downloaded stream content and any audio files.

> See also [`Radio2-PAX`](../Radio2-PAX/) — the later, cleaned‑up modular rewrite.
