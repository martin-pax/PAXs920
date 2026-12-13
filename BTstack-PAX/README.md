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

## User guide

1. **Pair a device** (once): in the PAX status tool open *Bluetooth / Dock* and
   start pairing (this runs `pax_hid_host` with `PAIR=1`). Put the keyboard,
   mouse or gamepad into pairing mode. The PAX scans, lists the devices with
   numbers and names – pick yours. A **classic keyboard** shows a PIN: type it
   on the Bluetooth keyboard and press Enter. Mice and gamepads pair without a PIN.
2. **Everyday use**: `pax_hid_host` starts at boot (from the clock) and connects
   every paired device; devices that wake up later reconnect by themselves.
   Several devices can be connected at the same time.
3. **In the applications**: the **ZX Spectrum**, **PC / Windows 3.1**,
   **Teletext** and **Apple (Basilisk II)** front‑ends read the keyboard /
   mouse / gamepad directly (keys, mouse moves and buttons, joystick axes).
4. **Forget a device**: remove its line from
   `/data/app/MAINAPP/btstack/paired` (link keys and HID descriptors are in the
   same folder).

Connected devices are listed in `/tmp/bthid_devs`. Audio devices (headphones)
are not supported – that would need an A2DP source with SBC encoding.

`pax_hid_host.c.bak*` — development versions kept as stored.
