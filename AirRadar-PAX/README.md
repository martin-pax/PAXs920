# AirRadar — RADAR plane/meteo for PAX S920

A round, sonar‑style radar on the PAX screen: **live aircraft** around you (from adsb.fi) and the
**precipitation radar** of the Czech Hydrometeorological Institute (ČHMÚ) on top of it.
Inspired by the ESP32 Plane Radar by MatixYo and the Czech ESP‑MeteoRadar projects.

It is the `radar.so` module, started from the clock menu ([HODINy](../HODINy-PAX/)),
**page 4, key 7 — "RADAR plane/meteo"**. It needs Wi‑Fi.

---

## User guide

### Start

Clock → menu page 4 → **7 RADAR plane/meteo**. The radar waits for Wi‑Fi, finds your location
(on the first start from the IP address, see *Choosing your location*) and starts drawing.
Aircraft are refreshed every 5 seconds, the rain map every 5 minutes.

### What you see

- **Aircraft** as small triangles pointing where they fly. The short line in front of each one
  shows where it will be **in one minute**; behind it is its **trail**. The **colour** is the
  altitude (the legend is in the panel):

  | Colour | Altitude |
  |--------|----------|
  | yellow | below 3 000 ft (~900 m) |
  | lime green | 3 000 – 10 000 ft |
  | green‑turquoise | 10 000 – 20 000 ft |
  | light blue | 20 000 – 30 000 ft |
  | violet | above 30 000 ft (~9 km) |
  | grey | on the ground |
- Next to each aircraft its **callsign** and **flight level** (at 100 and 200 km only the
  selected one is labelled, otherwise the screen is too full).
- Aircraft just outside the range are **dots on the rim**.
- **Airports** as small marks with their ICAO code.
- The **rotating sweep** line, and the range rings with their distance.
- **Rain / snow** in the usual radar colours (blue = light … red/violet = heavy), when meteo is on.
- The **panel** shows the time, the place, the range, the number of aircraft (`N letadel`, red when
  the download fails), the time of the rain map (`meteo HH:MM`, or `meteo vyp` = off), the key
  hints and the colour legend.

### Keys

| Key | Action |
|-----|--------|
| **1 / 3** | zoom in / out: 10, 25, 50, 100, 200 km |
| **4 / 6** | select the previous / next aircraft (the nearest first) |
| **5** or **green (ENTER)** | cancel the selection |
| **ALPHA** or **9** | precipitation overlay on / off |
| **7** | **choose the radar centre** (place / airport list, see below) |
| **8** | turn the screen by 90° (landscape, portrait, upside down; remembered) |
| **red X** | back to the clock |

### Touch

| Touch | Action |
|-------|--------|
| **tap an aircraft** | select it |
| **tap the panel** | cancel the selection |
| **swipe left / right** | change the range |
| **tap the time** in the panel | turn the screen by 90° |

### The selected aircraft

The selected aircraft is highlighted and the panel shows its details:
**callsign, registration, aircraft type and description, altitude in metres and flight level,
speed in km/h, track (`kurz`), distance from you and squawk**. An emergency squawk
(7500, 7600, 7700) is shown in red.

### Choosing your location — key 7

On the first start the radar guesses the location from the IP address. That is often wrong:
it shows where your internet provider is, not where you are. Choose the centre yourself:

1. Press **7** — the list **"Stred radaru"** (radar centre) opens.
2. **4 / 6** move up / down, **1 / 3** page up / down.
3. **5**, **green (ENTER)** or a **tap** on a line selects it; **red X** goes back without a change.

The list has about 40 airports — all Czech ones (Praha Ruzyně, Kbely, Vodochody, Brno, Ostrava,
Karlovy Vary, Pardubice, České Budějovice, Náměšť, Čáslav, Kunovice, Hradec Králové, Plzeň‑Líně,
Mnichovo Hradiště, Přerov) and the main ones in Slovakia, Austria, Germany, Poland and Hungary.
The last line, *podle IP adresy*, uses the IP guess again. The choice is saved and used on every
start.

### Your own places and airports

Create `/data/app/MAINAPP/radar_apt.txt`, one place per line — `ICAO latitude longitude Name`.
Use `-` instead of the ICAO code for a place that is not an airport (it is offered as a centre,
but not drawn on the radar). Lines starting with `#` are ignored:

```
LKCS 48.9464 14.4275 Ceske Budejovice
- 49.3961 15.5912 Jihlava
```

Coordinates are in decimal degrees (e.g. on mapy.cz: right click → copy coordinates). The places
appear at the end of the list after the next start of the radar; airports with a code are also
drawn on the radar.

### Files on the device

| Path | Content |
|------|---------|
| `/data/app/MAINAPP/lib/so/radar.so` | the program |
| `/data/app/MAINAPP/radar.cfg` | settings: `lat lon range meteo place`, e.g. `50.0755 14.4378 2 1 Praha` (range = 0–4 for 10/25/50/100/200 km, meteo 1 on / 0 off); can be written by hand |
| `/data/app/MAINAPP/radar_apt.txt` | your own places and airports (optional) |
| `/data/app/MAINAPP/radar.rot` | screen orientation |

### Notes

- Aircraft data come from the community receivers of **adsb.fi**; in places with few receivers,
  or for aircraft flying low, some planes are missing — like on any ADS‑B map.
- The rain map covers the area of the ČHMÚ composite (Czech Republic and its surroundings,
  lat 48.0–51.5, lon 11.3–19.6). Outside it the radar shows aircraft only.
- Between two downloads the positions are calculated from speed and track, so the aircraft move
  smoothly.

---

## How it works

- Aircraft: **adsb.fi Open Data** `https://opendata.adsb.fi/api/v3/lat/<lat>/lon/<lon>/dist/<NM>`
  (JSON, no key), every 5 s.
- Precipitation: **ČHMÚ open data** `https://opendata.chmi.cz/meteorology/weather/radar/composite/maxz/png/`,
  the newest PNG every 5 min. The map is the 598×378 Web‑Mercator sub‑image at (0,82) of the
  680×460 picture, lat 48.047–51.458, lon 11.267–19.624; grey pixels (frame, labels) are skipped.
- Location: `radar.cfg`, otherwise by IP (ip-api.com), otherwise Prague.
- Direct HTTPS on the PAX (Mbed‑TLS, own DNS), no proxy. Drawing goes into a logical buffer that is
  rotated into the 320×240 framebuffer, so all four orientations work; touch is mapped back.

## Build

```
radar-v2/build.sh [push]
```

It uses `../textCZ-RSS-PAX/https_get.c` (HTTPS client), `puff.c` (inflate for the PNG), Mbed‑TLS
and `stb_image.h`. `radar_hosttest.c` runs the same code on a PC (writes screenshots).
`radar (pred_rotaci).c` is the version before the rotation support, `radar (pred_mista).c` the one
before the place picker.

## v1 — the first HTTPS experiment (`radarHTTPS.c`)

The first version that fetched live ADS‑B data over HTTPS and drew it to `/dev/fb`:

* `radarHTTPS.c` — the app: HTTPS fetch + parse + framebuffer display
* `https.h` — small HTTPS client helper
* `https_test.c` — standalone HTTPS connectivity test
* `runRADAR.sh` — build / upload

It was built against the **pax-terminal** SDK (https://github.com/kkozlik/pax-terminal, commit
`62377bb`, bundles Mbed‑TLS, ~0.5 GB, not included here).

## Credits

- Aircraft data: [adsb.fi](https://adsb.fi/) Open Data (community ADS‑B network).
- Precipitation radar: Czech Hydrometeorological Institute (ČHMÚ), open data.
- Location by IP: ip-api.com.
- Idea: ESP32 Plane Radar by MatixYo, ESP‑MeteoRadar.
- `stb_image.h` by Sean Barrett (public domain), `puff.c` by Mark Adler, Mbed‑TLS (Apache‑2.0).
