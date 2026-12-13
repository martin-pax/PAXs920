# AirRadar — flight radar over HTTPS for PAX S920

## radar-v2 — RADAR plane/meteo (current, `radar-v2/radar.c`)

Round sonar‑style radar (inspired by the ESP32 Plane Radar by MatixYo and the Czech
ESP‑MeteoRadar variants), launched from the clock (page 4, key 7):

* aircraft from **adsb.fi Open Data** (`https://opendata.adsb.fi/api/v3/lat/<lat>/lon/<lon>/dist/<NM>`,
  every 5 s): heading triangles coloured by altitude, 1‑minute speed vectors, trails,
  callsign + flight level, positions dead‑reckoned between fetches, aircraft beyond
  the range shown as rim dots, major airports, rotating sweep;
* **precipitation overlay from the Czech Hydrometeorological Institute (CHMU)**
  open data (`opendata.chmi.cz/.../radar/composite/maxz/png/`, every 5 min) — the map
  is the 598×378 Web‑Mercator sub‑image at (0,82), lat 48.047–51.458, lon 11.267–19.624;
* location from `/data/app/MAINAPP/radar.cfg`, otherwise by IP (ip-api.com), otherwise Prague;
* keys 1/3 range (10–200 km), 4/6 select aircraft (detail panel: registration,
  type, altitude, speed, track, distance, squawk), ALPHA meteo on/off; touch tap
  selects, swipe changes range; four screen orientations (key 8 or tap the clock).
`radar (pred_rotaci).c` is the version before the rotation support.

### User guide

Start: clock → menu page 4 → **7 RADAR plane/meteo**. It waits for Wi‑Fi, finds
your location (first start) and draws the radar.

| Key | Action |
|-----|--------|
| **1 / 3** | zoom in / out (10, 25, 50, 100, 200 km) |
| **4 / 6** | select previous / next aircraft (nearest first) |
| **5** or **ENTER** | cancel the selection |
| **ALPHA** or **9** | precipitation overlay on / off |
| **8** | rotate the screen by 90° (landscape, portrait, …; remembered) |
| **red X** | quit |

Touch: **tap an aircraft** to select it, tap the panel to deselect,
**swipe left / right** to change the range, **tap the time** in the panel to
rotate the screen.

The selected aircraft gets a detail panel (registration, type, altitude, speed,
track, distance, squawk). Colours: altitude of the aircraft; a short line in
front = where it will be in one minute.

**Your location**: create `/data/app/MAINAPP/radar.cfg` with one line
`lat lon range meteo place`, e.g. `50.0755 14.4378 2 1 Praha`
(range = index 0–4 of the list above, meteo = 1 on / 0 off). Without it the
location is guessed from your IP address. The orientation is stored in
`/data/app/MAINAPP/radar.rot`.

Build: `radar-v2/build.sh [push]` (uses `../textCZ-RSS-PAX/https_get.c`, `puff.c`,
Mbed‑TLS and `stb_image.h`); `radar_hosttest.c` runs it on a PC.

## v1 (first HTTPS experiment)

Shows live flight / ADS‑B style data on the **PAX S920** terminal, fetched over
**HTTPS** (TLS) and drawn to `/dev/fb`.

## Sources (the PAX‑specific part)

* `radarHTTPS.c` — the app: HTTPS fetch + parse + framebuffer display
* `https.h` — small HTTPS client helper
* `https_test.c` — standalone HTTPS connectivity test
* `runRADAR.sh` — build / upload

## Dependency (not vendored)

The TLS stack and PAX build environment come from the **pax-terminal** SDK
(https://github.com/kkozlik/pax-terminal, commit `62377bb`), which bundles
**Mbed‑TLS**. That tree is ~0.5 GB and is *not* included here; clone it separately
and build `radarHTTPS.c` against it. Only the few application files above are kept.
