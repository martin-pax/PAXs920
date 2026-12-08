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
  selects, swipe changes range.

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
