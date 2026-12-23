# PAXs920

Homebrew software, ports and experiments for the **PAX S920** payment terminal
(ARM1136J‑S / ARMv6, 320×240 colour LCD, PIN pad, resistive touch, USB‑OTG,
thermal printer).

Native code is cross‑compiled for ARMv6 soft‑float, delivered as shared libraries
pushed into application slots of the stock firmware, and launched from a custom
clock front‑end. This repository collects the source, build and upload scripts,
and historical versions of each application.

## ⚠️ Autorská práva / Copyright — please read

> **🇨🇿 Česky**
>
> **Poznáte‑li v těchto programech svůj software nebo svá data a nesouhlasíte s jejich použitím zde,
> napište mi prosím a okamžitě je odstraním.**
>
> Kde to jen trochu šlo, autory jsem kontaktoval a jejich souhlas máme. U ostatních starých (retro)
> programů a dat předpokládáme, že dnes už nemají jinou než archivní hodnotu — tímto se je snažíme
> zachránit před zapomenutím, ne na nich vydělávat. Vše je nekomerční hobby projekt.
>
> Napište prosím přes **[GitHub Issues](https://github.com/martin-pax/PAXs920/issues)** (stačí název
> programu a co máme odstranit).

> **🇬🇧 English**
>
> **If you recognise your own software or data anywhere in these programs and you do not agree with its
> use here, please let me know and I will remove it immediately.**
>
> Wherever it was at all possible, I contacted the authors and we have their consent. For the other old
> (retro) programs and data we assume they now have no value other than an archival one — this project is
> an attempt to preserve them, not to profit from them. Everything here is a non‑commercial hobby project.
>
> Please write via **[GitHub Issues](https://github.com/martin-pax/PAXs920/issues)** (the name of the
> program and what should be removed is enough).

## Projects

Almost every project has an English **user guide** in its README (how to start it
from the clock menu, keys, touch gestures, where to put files).

### Emulators

| Project | System | Status |
|---------|--------|--------|
| [ZX-PAX](ZX-PAX/) | ZX Spectrum 48K/128K | working (UnrealSpeccy Portable port; older `z80emu` build kept) |
| [GameBoy-PAX](GameBoy-PAX/) | Game Boy / Color / Advance | working (libretro frontend: gpSP + gnuboy + Gambatte) |
| [C64-PAX](C64-PAX/) | Commodore 64 | working — Frodo Lite at full speed, games playable (no sound yet); user guide |
| [SEGA-PAX](SEGA-PAX/) | Mega Drive / Genesis | working with sound (PicoDrive); user guide |
| [PC-DOS-PAX](PC-DOS-PAX/) | x86 PC / DOS / Win 3.1 | tiny386 runs Win 3.1 with absolute mouse (VBADOS); Faux86, 8086tiny — user guide |
| [PMI-80-PAX](PMI-80-PAX/) | Tesla PMI-80 (Intel 8080) | working — user guide |
| [NuPogodi-PAX](NuPogodi-PAX/) | Elektronika "Nu, Pogodi!" Game & Watch | working (framebuffer port) — user guide |
| [Pacman-PAX](Pacman-PAX/) | Namco Pac-Man arcade (Z80) | working — PaxMan, PacBox port by our friends at 370network (user guide) |
| [CSRetro-PAX](CSRetro-PAX/) | **CS retro 8bit**: Tesla Ondra SPO 186, Tesla PMD 85, Maťo, ZPA IQ 151, TNS GC, TNS HC‑08 (beta), SAPI‑1 with network BomberNet over WiFi | working — C ports of Petr Bláha's web emulators (+ TNS Java emulator); TNS HC‑08 boots TNS‑DOS 2.23 (own emulation); user guide |
| [CSRetro-SDL](CSRetro-SDL/) | **CS retro 8bit for Linux / WSL** (SDL2): the same seven computers on a PC, native 512-dot picture, gamepad, drag & drop | working — contributed by ikonko @Sindik.AT |
| [Ti59-PAX](Ti59-PAX/) | **TI-59 / TI-58C / TI-58** programmable calculator with the 14 modules and the **PC-100C printer** on the thermal printer | working — Calc-U-59 core (GPL-3.0), original TI firmware; user guide |
| [SORDM5-PAX](SORDM5-PAX/) | SORD M5 (Z80 + TMS9918A + SN76489) | working with sound — user guide — contributed by P3T3 |

### Apps & tools

| Project | What it does |
|---------|--------------|
| [BadApple-PAX](BadApple-PAX/) | "Bad Apple!!" video + Opus sound — demo/test of display, speaker, touch screen and printer (paxdemo by our friends at paxdevs); removed from the menu in update v28 |
| [Telnet-PAX](Telnet-PAX/) | Network shell on port 2323 (BusyBox) — user guide; end each command with ` ;` |
| [HODINy-PAX](HODINy-PAX/) | Home screen: watch‑style clock + 4‑page app launcher (with Python dial generators) — user guide |
| [FileManager-PAX](FileManager-PAX/) | Two‑panel file manager (MC‑style): rotation (2 panels landscape / 1 portrait), image + text + hex view, copy/delete, FTP client planned — user guide |
| [MP3Radio-PAX](MP3Radio-PAX/) | Internet MP3 radio + **Winamp 2** player with real .wsz skins (libmad) — user guides |
| [Radio2-PAX](Radio2-PAX/) | Cleaner modular rewrite of the internet radio — user guide |
| [Rockbox-PAX](Rockbox-PAX/) | Rockbox (SDL build) port experiment — launch script + notes |
| [Teletext-PAX](Teletext-PAX/) | Czech TV teletext viewer — direct HTTPS + on‑device WebP, touch links, swipes — user guide |
| [textCZ-RSS-PAX](textCZ-RSS-PAX/) | RSS reader (HTTPS, diacritic fonts, touch, text browser) + ham DX‑cluster viewer — user guide |
| [FotoFrame-PAX](FotoFrame-PAX/) | Photo frame + image/SVG→framebuffer tools + ZX `.scr` viewer + tiny terminal |
| [SDR-PAX](SDR-PAX/) | SDR receiver remote display front‑end |
| [ATMprint-PAX](ATMprint-PAX/) | Thermal‑printer logo/receipt printing experiments — user guide |
| [WiFiPrinter-PAX](WiFiPrinter-PAX/) | Drive the thermal printer over the network (raw + IPP) — user guide |
| [WifiRescue-PAX](WifiRescue-PAX/) | Browser flasher (Web Serial): re-flash a bricked PAX over USB, no install |
| [VideoTEST-PAX](VideoTEST-PAX/) | Video player with sound: live Czech TV + films over HTTPS, local files, seeking — user guide |
| [AirRadar-PAX](AirRadar-PAX/) | RADAR plane/meteo: adsb.fi aircraft + CHMU precipitation overlay, place picker (key 7) — user guide |
| [BTstack-PAX](BTstack-PAX/) | Bluetooth keyboard / mouse / gamepad via user‑space BTstack (HID host) — user guide |
| [JieFeng-PAX](JieFeng-PAX/) | paxdevs/libpax demos + a Game Boy Color port (rhgndf/paxgbc) — user guide |
| [DOOM-PAX](DOOM-PAX/) | DOOM (fbdoom) on PAX + the "Hrdzavý zajac" game launchers |
| [Dock-B920-RE](Dock-B920-RE/) | Reverse-engineering notes + read-only tool for the **B920 dock/base** link (own hardware): cbinder→handset→ttyAMA3 protocol, wire frame, libosal API inventory, findings |

_More projects (networking, root/jailbreak tooling, …) will be added as they are
documented and uploaded._

## Acknowledgements

Huge thanks to all the friends and fellow tinkerers who hack on the PAX
terminals in their spare time — for the shared dumps, the late‑night debugging,
the "try this" ideas, and above all for being willing to share what they figure
out so the rest of us can build on it. None of this would exist without that
open, generous spirit.

Thanks also to the authors of the upstream emulator cores this project builds on
(UnrealSpeccy Portable, gpSP, gnuboy, Gambatte, floooh/chips, Frodo, Faux86,
tiny386, 8086tiny, PicoDrive, and others), pl_mpeg, libmad, ESPflix, BTstack, Mbed‑TLS, simplewebp, stb_image,
VBADOS, and the open data of adsb.fi, CHMU and Czech Television — credited in each project's README.

_(Want your name or handle here? Send it and it goes in.)_

## Conventions

* Native code is cross-compiled with `arm-linux-gnueabi-` for ARMv6 soft-float
  (glibc ≤ 2.15), delivered as a shared library with `_init()` as the entry point.
* Each emulator draws to `/dev/fb` (320×240 RGB565), plays sound via OSS
  (`/dev/snd/dsp`) and reads the PIN pad / touch screen / USB-OTG keyboard.
* Large upstream emulator cores are referenced by URL + commit (and a patch where
  locally modified) rather than vendored; small single-file cores are vendored.
* **No game ROMs, disk images or copyrighted system files** are included — only
  source, build scripts and the ROM/system data required to boot where
  redistribution is permitted.
