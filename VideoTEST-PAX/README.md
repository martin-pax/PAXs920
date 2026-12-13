# VideoTEST-PAX

A video playground for the PAX S920: plays **MPEG‑1 video** on the 320×240
screen, from local files or streamed over **HTTPS** from the author's own web
server (live Czech TV channels and the ESPflix film collection).

Status (v0.8, December 2026): picture works on the device, both from files and
from the network (live TV at 25 fps, ~500 kbit/s). Sound decoding works and is
verified on a PC; **sound output on the device is still being fixed**.

![Sintel streamed over HTTPS (host test render)](screenshot_sintel.png)

_Sintel © Blender Foundation, CC BY 3.0._

## User guide

### Starting

On the clock home screen, go to **menu page 4** and press **8 – VideoTEST**.
The menu shows the version in the top-left corner (e.g. `VideoTEST v0.8`).

### Menu

| Line | What it is |
|------|------------|
| `NET  NET test` | Checks DNS and HTTPS to the video server and to adsb.fi, shows the result on screen |
| `TV   CT1 … CT5` | Live Czech TV: ČT1, ČT2, ČT sport, ČT24, ČT art |
| `FLIX …` | 14 films of the ESPflix collection (Sintel, Spring, Charade, …) |
| `FILE …` | Local videos from `/data/app/MAINAPP/video/` |

| Key | In the menu |
|-----|-------------|
| **2 / 8** | move up / down |
| **4 / 6** | page up / page down |
| **5** or **ENTER (green)** | play the selected line |
| tap a line | play it (tap the header = page up, below the list = page down) |
| **red X** | quit back to the clock |

### While playing

| Key | Action |
|-----|--------|
| **1 / 3** | volume down / up (10 % steps) |
| **4 / 6** | previous / next channel or film |
| **5** or tap the screen | pause / resume |
| **0** | timing mode: normal ↔ `MAX` (decode as fast as possible – a benchmark) |
| **red X** | back to the menu |

The top bar shows the name and the download state (speed in kbit/s, or a
message such as `kanal se zapina...` = the channel is starting). The bottom bar
shows the real frame rate, decode time per frame, `A…` = milliseconds of sound
queued in the speaker, and `q…` = downloaded chunks waiting.

Live TV starts about 30 s behind the broadcast and waits for ~10 s of video
before it starts (`zasoba x/5`), the same buffering the web player uses.

### Local files

Copy MPEG‑1 files to `/data/app/MAINAPP/video/`:

* `*.mpg` – MPEG program stream (picture only), e.g.
  `ffmpeg -i in.mp4 -vf scale=320:-2 -c:v mpeg1video -b:v 600k -bf 0 -an out.mpg`
* `*.ts` – MPEG transport stream with MPEG‑1 video (PID 0x100) and MP2 sound
  (PID 0x101) or SBC sound (PID 0x102), e.g.
  `ffmpeg -i in.mp4 -vf scale=320:-2 -c:v mpeg1video -b:v 600k -bf 0 -c:a mp2 -ac 1 -b:a 64k -f mpegts out.ts`

Keep the width at 320–352 px and avoid B‑frames (`-bf 0`).

### Configuration

`/data/app/MAINAPP/videotest.cfg` (optional, one setting per line):

```
auth user:password        # HTTP Basic login for the live TV folder
base https://host/path/   # video server (default: the author's server)
dns host 1.2.3.4          # fallback address if DNS fails on the PAX
```

The login is **not** part of this repository.

## How it works

* **Video**: [pl_mpeg](https://github.com/phoboslab/pl_mpeg) (MIT, vendored
  `pl_mpeg.h`) decodes MPEG‑1; a small own MPEG‑TS demuxer feeds it. Integer
  YCbCr→RGB565 conversion, scaled to 320 px width. On the device a 320×180
  frame takes ~9 ms, 352×192 about 16–20 ms.
* **Network**: a forked background process downloads into `/tmp/vt/` (live TV:
  HLS playlist + 2‑s segments, keeps the channel alive by reading `want.txt`
  every 10 s; films: 384 KB HTTP Range chunks). The player reads and deletes
  the chunks in order. HTTPS = `textCZ/https_get.c` (mbedTLS, own DNS).
* **Sound** (`vt_audio.c`): MP2 via libmad (fixed point, ARM assembler IMDCT –
  the same build as the Winamp player), SBC via Peter Barrett's decoder from
  [ESPflix](https://github.com/rossumur/espflix) (downloaded by the build script,
  not vendored). Resampled to 32 kHz stereo for OSS. The sound clock drives the
  picture (frames are shown by PTS, late frames are dropped).
* Debug log: `/tmp/videotest.log` (every network step, crashes with PC/LR,
  signals). Self-test: put `"<menu line> <seconds>"` into
  `/data/app/MAINAPP/videotest.flag`.

## Lessons learned on this device

* `long` is 32‑bit: `tv_sec * 1000000L` overflows – use `long long`.
* The device glibc has **no `stat()`/`fstat()`/`lstat()`** symbols (only
  `__xstat`); a `.so` that imports them dies with exit code 127 the first time
  the call is reached. `build.sh` now refuses to build such a library.

## Build

```
./build.sh [push [ACM0]]     # ARM: videotest.so -> /data/app/MAINAPP/lib/so/videotest.so
./hostbuild.sh               # PC test build (curl instead of mbedTLS, simulated speaker)
./vt_host ct4 20 out.ppm     # live channel (VT_AUTH=user:pass), or flix:sintel, or a .ts file
```

Paths in the scripts follow the author's source tree (`pax_mp3radio/libmad`,
`textCZ`, `AIRradarHTTPS/.../mbedtls`). `videotest (v0.1).c` is the first,
file-only version kept for reference.

Thanks: phoboslab (pl_mpeg), rossumur / Peter Barrett (ESPflix, SBC decoder),
Underbit (libmad), Czech Television (live streams).
