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
`radar (pred_rotaci).c` is the version before the rotation support,
`radar (pred_mista).c` the one before the place picker (key 7).

### User guide

Start: clock → menu page 4 → **7 RADAR plane/meteo**. It waits for Wi‑Fi, finds
your location (first start) and draws the radar.

| Key | Action |
|-----|--------|
| **1 / 3** | zoom in / out (10, 25, 50, 100, 200 km) |
| **4 / 6** | select previous / next aircraft (nearest first) |
| **5** or **ENTER** | cancel the selection |
| **ALPHA** or **9** | precipitation overlay on / off |
| **7** | **choose the radar centre** (place / airport list, see below) |
| **8** | rotate the screen by 90° (landscape, portrait, …; remembered) |
| **red X** | quit |

Touch: **tap an aircraft** to select it, tap the panel to deselect,
**swipe left / right** to change the range, **tap the time** in the panel to
rotate the screen.

The selected aircraft gets a detail panel (registration, type, altitude, speed,
track, distance, squawk). Colours: altitude of the aircraft; a short line in
front = where it will be in one minute.

### Choosing your location – key 7

On the first start the radar guesses the location from the IP address. That is
often wrong (it shows where your internet provider is, not where you are), so:

1. Press **7** – the list **"Stred radaru"** (radar centre) opens.
2. **4 / 6** move up / down, **1 / 3** page up / down.
3. **5**, **green (ENTER)** or **tap** a line selects it; **red X** goes back
   without a change.

The list has ~40 airports with names – all Czech ones (Praha Ruzyně, Kbely,
Vodochody, Brno, Ostrava, Karlovy Vary, Pardubice, České Budějovice, Náměšť,
Čáslav, Kunovice, Hradec Králové, Plzeň‑Líně, Mnichovo Hradiště, Přerov) and
the main ones in Slovakia, Austria, Germany, Poland and Hungary. The last line
*podle IP adresy* uses the IP guess again. The choice is saved in
`/data/app/MAINAPP/radar.cfg` and used on every start. The panel shows the
hint `7 misto`.

**Your own places and airports**: create `/data/app/MAINAPP/radar_apt.txt`,
one per line – `ICAO latitude longitude Name`; use `-` instead of the ICAO code
for a place that is not an airport (it is then offered as a centre but not
labelled on the radar). Lines starting with `#` are ignored:

```
LKCS 48.9464 14.4275 Ceske Budejovice
- 49.3961 15.5912 Jihlava
```

Coordinates in decimal degrees (e.g. from mapy.cz → right click → copy
coordinates). The places appear at the end of the list after the next start of
the radar; airports with a code are also drawn on the radar.

`radar.cfg` can also be written by hand: `lat lon range meteo place`, e.g.
`50.0755 14.4378 2 1 Praha` (range = index 0–4 of 10/25/50/100/200 km, meteo
1 on / 0 off). The screen orientation is stored in `/data/app/MAINAPP/radar.rot`.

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
