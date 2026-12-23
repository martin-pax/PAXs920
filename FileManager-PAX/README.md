# File manager — two-panel file browser for PAX S920

A lightweight **Midnight-Commander-style two-panel file manager** for the PAX, written from scratch
on the framebuffer + keypad (porting real MC would be far too heavy). It also **shows pictures** and
has a built-in **text viewer** and **hex view** — it replaces the old "some pictures" item.

Started from the clock menu ([HODINy](../HODINy-PAX/)), **page 1, key 7** (`lib/fm.so`).

## Layout

- **Landscape** (turn the terminal sideways): **two panels** side by side.
- **Portrait** (upright): **one panel**.
- `ALPHA` rotates by 90° and switches between the two (the arrow keys are remapped so "up" is always
  visually up). The chosen orientation and both panel paths are remembered in `fm.cfg`.

## Keys

| Key | Action |
|-----|--------|
| **2 / 8** | move up / down |
| **4 / 6** | switch panel (landscape) / page up-down (portrait) |
| **green** | open folder / open file (image or text) |
| **yellow `<`** | go up a folder (`..`) |
| **ALPHA** | rotate 90° (2 panels ↔ 1 panel) |
| **red X** | quit |
| **FUNC + ALPHA** | help popup (English) |

F-keys are **FUNC then a digit**:

| F-key | Action |
|-------|--------|
| **F1 / F2** | focus left / right panel |
| **F3 View** | image (bmp/jpg/png/gif, fullscreen) or **text** viewer |
| **F4 Edit** | **hex** view (offset + hex + ASCII; editing coming) |
| **F5 Copy** | copy the selected file to the other panel |
| **F6 Move / F7 MkDir** | *(coming)* |
| **F8 Delete** | delete file/empty folder (asks first) |
| **F9 FTP** | *(coming — connect to another PAX's FTP server)* |
| **F10** | quit |

## Status

Working: two/one-panel browsing with rotation, image viewer, text viewer, hex view, copy, delete.
Coming: hex **editing** (via an on-screen 0–F touch pad, since the keypad has no A–F), Move/Rename/MkDir
(need text input), and an **FTP client** on F9 to browse/copy to another PAX running the FTP server
([ATMprint/FTP tooling]).

## Build

```
arm-linux-gnueabi-gcc -O2 -fPIC -fsigned-char -std=gnu99 -w -shared -nostartfiles \
    -o fm.so fm.c ../glibc_compat.c -lm
```

- `font8x8_basic.h` — 8×8 ASCII font (included here).
- `stb_image.h` — image decoder (public domain, Sean Barrett / nothings/stb); copy it next to `fm.c`
  (the same file is in [AirRadar-PAX](../AirRadar-PAX/radar-v2/)). Built with `STBI_NO_STDIO` and only
  JPEG/PNG/BMP/GIF; it pulls in `pow`, so link `glibc_compat.c` (see [ZX-PAX](../ZX-PAX/)) to pin it to
  the old PAX glibc.
- Result links **GLIBC_2.4 only**; copy with `client.py ACM0 push fm.so /data/app/MAINAPP/lib/fm.so`.

## Credits

Framebuffer/keypad frontend and the rotation scheme follow the other PAX ports (ZX-PAX / CSRetro-PAX).
`stb_image.h` by Sean Barrett (public domain). `font8x8_basic.h` public-domain 8×8 font.
