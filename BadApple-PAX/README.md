# Bad Apple!! on PAX S920 — video, sound, touch & printer demo

The famous black-and-white **"Bad Apple!!"** shadow-art video playing on the
**PAX S920** with sound. It is a showcase and a hardware test in one: while the
video runs you can try the **touch screen**, the **volume** and the **thermal
printer**.

It is the *paxdemo* program from our friends at
[paxdevs](https://github.com/paxdevs/paxdemo) — a friendly collaboration with
another team hacking PAX terminals, built on their `libpax` SDK. Thanks!
The source (with our small helper scripts) is in
[`../JieFeng-PAX/paxdemo/`](../JieFeng-PAX/paxdemo/).

## Start

Clock menu ([HODINy-PAX](../HODINy-PAX/)) → **page 1** → **4 — BadApple video**.
The video starts immediately with sound and returns to the menu when it ends.

## Keys and touch

| Input | Action |
|-------|--------|
| **touch** anywhere | draws a crosshair at the touched point (magenta vertical + cyan horizontal line) — a quick **touch screen test**: the lines must cross exactly under your finger |
| **2** | volume up |
| **8** | volume down |
| **1** | **print** the current video frame on the thermal printer (enlarged, black & white) |
| **red X** | stop and go back to the menu |

The crosshair is painted over the video and gets erased by the following
frames, so you can draw with your finger while it plays.

## Files on the terminal

| File | What it is |
|------|-----------|
| `/data/app/MAINAPP/lib/BadApple.so` | the player (`libpaxdemo.so`) |
| `/data/app/MAINAPP/lib/video.frames` | the video, pre-converted |
| `/data/app/MAINAPP/lib/audio.opus` | the soundtrack |

The media files are not in this repository (the video and song are someone
else's work); make them from your own copy as below.

## How the media are stored

**Video — `video.frames`:** 240×180 pixels, **1 bit per pixel** (pure black /
white), run-length encoded and played at 60 fps. Each byte is one run: the top
bit is the colour (1 = white), the lower 7 bits the number of pixels (1–127).
Runs go row by row; every 240×180 = 43 200 pixels make one frame and frames
simply follow each other (no header). The whole clip is about 8.8 MB.

**Sound — `audio.opus`:** the **Opus** codec in an **Ogg** container (that is
what a `.opus` file is), **mono, 48 kHz**. The player decodes it with
`libopusfile` and sends it to the speaker (`/dev/snd/dsp`) as 16-bit stereo,
the same sample on both channels. The whole song is about 1.6 MB.

## Making your own video

The scripts are in [`../JieFeng-PAX/paxdemo/generate/`](../JieFeng-PAX/paxdemo/generate/)
(Python 3 with `opencv-python`, `tqdm`, `moviepy` and ffmpeg):

```bash
python3 generatevideoframes.py myvideo.mp4      # -> video.frames (240x180, threshold at 50 % grey)
python3 generOpus.py                            # MP4 -> mono 48 kHz Opus (set the file names inside)
# or simply:  ffmpeg -i myvideo.mp4 -vn -ac 1 -ar 48000 -c:a libopus audio.opus
```

Then upload (USB, `client.py` from this project):

```bash
python3 client.py ACM0 push video.frames /data/app/MAINAPP/lib/video.frames
python3 client.py ACM0 push audio.opus   /data/app/MAINAPP/lib/audio.opus
```

Tips: high-contrast clips (silhouettes, line art, shadow plays) look best,
because every pixel is only black or white. The player always runs at 60 fps,
so a 30 fps source plays twice as fast — convert it to 60 fps first
(`ffmpeg -i in.mp4 -filter:v fps=60 out.mp4`) to keep the picture in sync with
the sound. `generateColorframes.py` is an unfinished experiment for a colour
format; the current player can't play it.

> **Note (Dec 2026):** from WiFi update v28 on, Bad Apple is no longer in the clock menu — page 1
> key 4 now starts [CS retro 8bit](../CSRetro-PAX/) (there is a better video player,
> [VideoTEST](../VideoTEST-PAX/)). Older updates (v27 and before) still contain Bad Apple.
