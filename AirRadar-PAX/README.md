# AirRadar — flight radar over HTTPS for PAX S920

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
