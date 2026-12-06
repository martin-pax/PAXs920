# pax_mp3radio — internet radio for PAX S920

Internet MP3 radio for the **PAX S920** terminal: fetches a stream, decodes MP3
with the single‑header **minimp3** (public domain), resamples to stereo 32000 Hz
with a fast fixed‑point resampler and plays through OSS, with a skinned on‑screen
display.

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
