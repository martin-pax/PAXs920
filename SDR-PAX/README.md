# SDR remote for PAX S920

A small client that turns the **PAX S920** terminal into a remote front‑end /
display for an SDR (software‑defined radio) receiver.

`SDRtest.c` draws a spectrum/UI to `/dev/fb` (using `fontCZ.h` and the
`FreeSans15pt8b.h` bitmap font) and reads the PIN pad for tuning/control. Build
with `prelozit.sh`.

## User guide

Early test: build with `prelozit.sh`, run `SDRtest.so`; it draws the spectrum /
control screen and reads the PIN pad. There is no slot in the clock menu yet.

> Early test stage.
