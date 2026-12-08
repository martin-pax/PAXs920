# BTstack-PAX — Bluetooth keyboard, mouse and gamepad for PAX S920

The stock firmware's Bluetooth stack (Broadcom BSA) on the S920 has **no HID host**
(and the kernel has no Bluetooth subsystem or uinput), so Bluetooth keyboards could
not be used. This project runs **BTstack** (BlueKitchen) in user space directly on
the Bluetooth chip's UART instead.

* Chip: AP6212 / BCM43438 on `/dev/ttyAMA1`, firmware patch `4343A0.hcd` (copied from
  the system firmware), 115200 baud; power on/off via `ioctl(/dev/bluetooth, 0x5004)`.
* `pax-h4/` — copy of BTstack's `port/posix-h4` with:
  * `pax_hid_host.c` — HID host for **keyboards, mice and gamepads** (several at
    once): numbered scan with remote names, pairing with displayed PIN (legacy
    keyboards) or without authentication (mice/pads that ignore PIN 0000),
    paired list + saved HID descriptors in `/data/app/MAINAPP/btstack/`, devices
    reconnect by themselves, safe UART release on exit (stuck close fixed);
  * `btinput.h` — shared state for applications: `/tmp/btinput.state` (mmap) with a
    key bitmap (HID usages), mouse running sums + buttons, joystick axes/hat/buttons.
    Readers: `btin_open()` / `btin_poll()`; used by the ZX, PC (tiny386), teletext and
    Apple (Basilisk II) front‑ends;
  * `main.c` — TLV link keys in `/data/app/MAINAPP/btstack/`, baud selectable by `BT_BAUD`.
* Upstream: https://github.com/bluekitchen/btstack commit `8084741` — not vendored;
  put `pax-h4/` into `port/` of that checkout and run `make pax_hid_host`
  (static binary, old PAX toolchain `arm-none-linux-gnueabi-gcc` / glibc 2.15).
  BTstack is free for non‑commercial use (see its LICENSE).
* Started/stopped and paired from the PAX status tool (menu "Bluetooth / Dock",
  not part of this repository); autostart at boot via the clock.

`pax_hid_host.c.bak*` — development versions kept as stored.
