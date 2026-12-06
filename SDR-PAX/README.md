# SDR remote for PAX S920

A small client that turns the **PAX S920** terminal into a remote front‑end /
display for an SDR (software‑defined radio) receiver.

`SDRtest.c` draws a spectrum/UI to `/dev/fb` (using `fontCZ.h` and the
`FreeSans15pt8b.h` bitmap font) and reads the PIN pad for tuning/control. Build
with `prelozit.sh`.

> Early test stage.
