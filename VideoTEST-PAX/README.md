# VideoTEST-PAX

A video player for the PAX S920: **MPEG‑1 video with sound** on the 320×240
screen – live Czech TV channels and a small film collection streamed over
**HTTPS** from the author's own server, plus local files.

Status (v0.18, December 2026): works on the device – picture and sound in sync,
live TV and films play smoothly, seeking, automatic access to the TV channels.
Distributed to other terminals by the WiFi update (full image **28 "Czech TV"**,
partial update **29**).

![Sintel streamed over HTTPS (host test render)](screenshot_sintel.png)

_Sintel © Blender Foundation, CC BY 3.0._

## User guide

### Starting

Clock home screen → **menu page 4** → **8 – VideoTEST**. The version is shown in
the top‑left corner of the menu (`VideoTEST v0.19`). Wi‑Fi must be connected.

### Menu

| Line | What it is |
|------|------------|
| `NET  NET test` | Checks DNS and HTTPS to the video server (and adsb.fi), shows the result, then the **TV licence** (see below) |
| `TV   CT1 … CT5` | Live Czech TV: ČT1, ČT2, ČT sport, ČT24, ČT art |
| `FLIX …` | Films: ZX81 – Sinclair (1981), ZX MiH, Sintel, Spring, Charade, Night of the Living Dead, … |
| `FILE …` | Local videos from `/data/app/MAINAPP/video/` |

| Key | In the menu |
|-----|-------------|
| **4 / 6** (or **2 / 8**) | move up / down |
| **1 / 3** | page up / down |
| **5** or **green (ENTER)** | play |
| tap a line | play it |
| **red X** | quit back to the clock |

### While playing

| Key | Action |
|-----|--------|
| **1 / 3** | volume down / up (10 % steps) |
| **4 / 6** | previous / next channel or film |
| **2** | jump **15 s forward** (films and local `.ts`; not live TV) |
| **8** | jump **15 s back** (stops at the beginning) |
| **5** or tap the screen | pause / resume |
| **0** | diagnostics on / off (off by default) |
| **9** | `MAX` mode – decode as fast as possible (benchmark) |
| **red X** | back to the menu (if the player ever stops responding, red X still quits after 2 s) |

Short messages appear on their own: volume, `PAUZA`, `+15 s 1:47`,
`nacitam…` / `zasoba x/8` while waiting for data.

**Live TV** starts about 30 s behind the broadcast and waits for ~16 s of video
first – Czech TV delivers data in ~8 s bursts.

**Seeking** estimates the position from the average data rate, so a jump can be
a few seconds off; after the jump the picture needs 1–2 s to refill.

### Access to the TV channels

The TV folder on the server needs a login. **Nothing has to be typed or sent:**
when a channel answers *401*, VideoTEST asks the server **once** for its own
device account (the same as the "allow this device" button on the web page)
and stores it in `/data/app/MAINAPP/videotest.cfg`. The top bar shows
`pristup ziskan: dev-…`. The server allows 10 new devices per month; when the
limit is used up the bar says `server: limit zarizeni vycerpan`.

### Diagnostics (key 0)

| Line | Meaning |
|------|---------|
| blue `CPU obr 52 sit 13 zv 0 volno 30` | CPU % used by the player (picture + sound decoding), the download process, the sound writer, and idle |
| yellow `ztraty V 0.8% A 2x 1.3s vyp 1` | dropped late video frames, how many times the sound ran dry + total silence, how many times it waited for the network |
| green `24.9 fps d15 A340 q3` | real frame rate, decode ms per frame, ms of sound queued, downloaded chunks waiting |

Everything is also written once per second to `/tmp/videotest.log` (plus every
network step, free memory, crashes with PC/LR, signals, watchdog).

### Local files

Copy MPEG‑1 files to `/data/app/MAINAPP/video/`:

* `*.ts` – MPEG transport stream, MPEG‑1 video on PID 0x100 + MP2 sound on
  PID 0x101 (or SBC on 0x102). This is the best format (sound, seeking):
  `ffmpeg -i in.mp4 -vf scale=320:176,fps=25 -c:v mpeg1video -b:v 450k -bf 0 -g 25 -c:a mp2 -ac 1 -ar 32000 -b:a 64k -f mpegts -mpegts_start_pid 0x100 out.ts`
* `*.mpg` – MPEG program stream, picture only.

### TV licence (from v0.19)

The TV channels need a licence from the server. The server keeps a list of PAXes (WiFi MAC address +
nickname); the number of licences is set there (now 20). After the network test the **NET test** shows:

* `licence OK: <nickname> (n/max)` — this PAX is registered (the login is saved again, e.g. after a reinstall);
* `bez licence, volno x z max` — not registered, free places left: **green** = register → type a
  **nickname** (3–16 characters A–Z 0–9 - _) on the touch keyboard (PAX digits work too, yellow = delete,
  green = done, red X = cancel) → the server gives the login and the TV works at once;
* `licence vycerpany` — all licences are used; ask the administrator.

The login is stored in `videotest.cfg` (line `auth`). Without it the TV shows *chybi licence – spust NET test*.
Protocol for the server (`<base>ct-novy/licence.php?mac=…[&nick=…]`, JSON answers `ok` / `unknown` /
`full` / `error`) is described in the comment above `lic_step()` in `videotest.c`.

### Configuration

`/data/app/MAINAPP/videotest.cfg` (optional, one setting per line):

```
auth user:password        # login for the TV folder (filled in by the NET test licence)
licurl https://…/licence.php  # licence server (default: <base>ct-novy/licence.php)
base https://host/path/   # video server (default: the author's server)
dns host 1.2.3.4          # fallback address if DNS fails on the PAX
```

## Server side

* **TV**: the author's server converts the ČT HLS streams with ffmpeg into
  MPEG‑1 320×180 25 fps + MP2 in 2‑s MPEG‑TS segments, only while somebody
  watches (the client reads `want.txt` every 10 s).
* **Films**: `paxflix/<film>/video.ts` – a light version made for the PAX by
  [`server/paxflix_convert.sh`](server/paxflix_convert.sh): MPEG‑1 320×176,
  24/25 fps, ~450 kbit/s, no B‑frames, MP2 mono 32 kHz. The original web
  versions (352×192, ~1 Mbit/s, SBC sound) used the whole CPU of the PAX and
  stalled; the player falls back to them only if a film has no light version.

## How it works

* **Video**: [pl_mpeg](https://github.com/phoboslab/pl_mpeg) (MIT, vendored) +
  own MPEG‑TS demuxer, integer YCbCr→RGB565. 320×176 takes ~15 ms per frame.
* **Network**: a forked, low‑priority download process writes chunks into
  `/tmp/vt/` (TV: playlist + segments; films: HTTP Range chunks of exactly
  1394 TS packets); the player feeds them in 24 KB steps between frames.
* **Sound** (`vt_audio.c`): MP2 via libmad (fixed point + ARM assembler), SBC
  via Peter Barrett's decoder from [ESPflix](https://github.com/rossumur/espflix)
  (fetched by the build script, not vendored). Resampled to 32 kHz stereo and
  written by a separate process with **blocking** writes into OSS through a
  shared ring buffer. The sound clock drives the picture.

## Lessons learned on this device

* `long` is 32‑bit – `tv_sec * 1000000L` overflows; use `long long`.
* The device glibc has **no `stat()`/`fstat()`/`lstat()`** (only `__xstat`); a
  `.so` importing them dies with exit 127 when the call is reached.
  `build.sh` refuses such a build.
* **Non‑blocking** `/dev/dsp` + `GETOSPACE` does not work (silence, queue always
  "full"); blocking writes from a separate process do
  (`vt_audio (v0.8 nonblock).c` is the failed attempt).
* HTTP Range chunks must end on a 188‑byte TS packet boundary, otherwise one
  packet per chunk is lost → blocky picture and crackling sound.
* Feeding a whole 256–384 KB chunk at once blocks the player long enough to
  starve sound and picture – feed in small steps.

## Build

```
./build.sh [push [ACM0]]     # ARM: videotest.so -> /data/app/MAINAPP/lib/so/videotest.so
./hostbuild.sh               # PC test build (curl instead of mbedTLS, simulated speaker)
./vt_host ct4 20 out.ppm     # live channel (VT_AUTH=user:pass), or flix:sintel, or a .ts file
VT_SEEKAT=6 ./vt_host flix:spring 14 out.ppm   # test seeking (+15 s at 6 s; "8,-" = back)
VT_PCM=out.pcm ./vt_host file.ts 20            # dump the decoded sound (32 kHz stereo s16)
```

Paths in the scripts follow the author's source tree (`pax_mp3radio/libmad`,
`textCZ`, `AIRradarHTTPS/.../mbedtls`). `videotest (v0.1).c` is the first,
file‑only version.

Thanks: phoboslab (pl_mpeg), rossumur / Peter Barrett (ESPflix, SBC decoder),
Underbit (libmad), Czech Television (live streams), Blender Foundation (Sintel,
Spring) the author of the ZX81 video and MiH Servis (*Toto bol počítač?!*, "ZX MiH") — both used with permission.
