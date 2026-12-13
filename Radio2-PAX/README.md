# Radio2 — internet MP3 radio for PAX S920

A clean, modular rewrite of the internet‑radio player for the **PAX S920**
terminal. Streams MP3 and decodes it with the single‑header **minimp3**
(public domain), rendering a simple UI to `/dev/fb` and playing through OSS.

Modules:

* `main.c` — entry point / glue
* `audio.c/.h` — streaming + minimp3 decode + OSS output
* `fb.c/.h` — framebuffer drawing
* `font.c/.h` — text rendering
* `kbd.c/.h` — PIN‑pad input
* `ui.c/.h` — station list / now‑playing UI
* `minimp3.h` — public‑domain MP3 decoder

## User guide

The station is fixed in `audio.h` (`HOST` / `PORT` / `PATH`, a Radio Kraków
MP3 stream). After start it connects and plays; the screen shows the station
and stream info, refreshed every second.

| Key | Action |
|-----|--------|
| **9** | volume up (5 % steps, up to 150 %) |
| **8** | volume down |
| **0** or **1** | stop and quit |

Build/run: `compile_radio.sh`, `runradio.sh`.

> See also [`pax_mp3radio`](../MP3Radio-PAX/) — the earlier, larger radio
> experiment this one was distilled from.
