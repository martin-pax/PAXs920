# Rockbox on PAX S920

An experiment to run **Rockbox** (the open‑source music‑player firmware, in its
application/SDL form) on the **PAX S920** terminal.

Rockbox was built as a Linux/SDL application against a **PAX‑patched SDL 1.2**
(the same `libSDL` used as a base for other PAX ports here) and launched with
`runRockbox.sh`, producing `rockbox.so` on the device.

Only the launch script is kept in this repository. **Not included** (and not
ours to redistribute):

* the full upstream Rockbox source tree and build output — get Rockbox from
  https://www.rockbox.org / https://github.com/Rockbox/rockbox
* the PAX‑patched SDL 1.2 archive and prebuilt `.so`
* test music files (copyrighted)

## User guide

Clock → menu page 2 → **3 RockBox** starts `rockbox.so` (if built and copied to
the device). Music goes to `/data/app/MAINAPP/rockbox/` – the same folder the
[Winamp player](../MP3Radio-PAX/) also plays from. Rockbox's own menus are used
(the controls depend on how the SDL build maps the keys).

This is a rough port kept mainly for reference; see `runRockbox.sh` for how it was
started on the device.
