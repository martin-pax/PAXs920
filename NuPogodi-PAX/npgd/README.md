# Game & Watch "Nu, Pogodi!" — Linux framebuffer port (320×240 RGB565)

Minimal Linux port rendering straight to `/dev/fb` (or `/dev/fb0`) at 16‑bpp RGB565.

## Build
```bash
cd gw_fb_port
make
```

## Run
```bash
sudo ./gw_fb
```

## Keys
- `1..8` — map to the original button matrix 1..8
- `Space` — toggle BA line
- `b` — toggle B line
- `q` — quit

Audio is stubbed. Timing ~125 Hz.
