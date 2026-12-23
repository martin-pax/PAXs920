# Dock-B920-RE — reverse engineering of the B920 dock / base link

Research notes and a read-only tool for understanding how the **PAX S920 handset** talks to its
**B920 dock (base)**. Everything here is **read-only study on the owner's own, decommissioned
hardware** — documenting a proprietary peripheral protocol for interop/repair. No payment data,
no keys, no exploit: there is deliberately **no firmware image, no signature bypass and no
jailbreak code** in this folder.

## What the dock is

The B920 base is **not a passive converter** — it is a **full Prolin 2.7 (ARM) computer** of its own
(`b_os 2.7.7.6268R`, `b_hw 02-00`), a sibling of the handset. When the handset is placed in the dock,
the kernel flags it at `/sys/devices/platform/misc/base_status/online = 1`. The dock can bring up its
own Ethernet (it got IP `192.168.0.11` on the owner's LAN from its own setup).

## How the handset talks to the base

```
app → libosal OsBase*/OsPort*/OsModem* → libcbinder.so → UNIX socket /tmp/handset_server
    → daemon  handset  (rt.app.basesupport) → /dev/ttyAMA3 → BASE (dock)
```

- **Transport:** Prolin `cbinder` IPC (not kernel binder). The transaction code equals the method
  index of the base-driver vtable in libosal: `Scan 0, Connect 1, Open 5, Update 7, Info 8`.
  `OsModem*` additionally use the same `/tmp/handset_server` AF_UNIX socket (8-byte headers, 3008-byte buffer).
- **Wire frame on `/dev/ttyAMA3`:**
  `STX(0x02) | LEN(16-bit big-endian) | SEQ | CMD | PARAM | payload | CRC-16/CCITT`
  total = LEN + 8, **460800 / 921600 baud, 8N1**, response matched by SEQ, retries on timeout.
- **Base commands:** `CMD_BASE_OPEN/CLOSE/CHECK`, `CMD_UART_*` (serial tunnel to the dock's own UARTs),
  `CMD_MODEM_*` (the dock's modem). `OsBaseInfo(buf,0x1000)` returns an XML blob with
  `B_BOOT/B_OS/B_HW/B_BOARDID/B_RAM/B_FLASH/B_SN/B_PN`.

Full details, function addresses and the libosal API inventory (324 functions) are in
[`PROTOKOL.md`](PROTOKOL.md) and [`libosal_exports.txt`](libosal_exports.txt).

## Key findings

- **The base firmware cannot be read over the protocol** — there is no dump / read-memory / download
  command. The base only reports versions and serial numbers.
- **`OsBaseUpdate` exists and works** (streams an image to the base in 4096-byte blocks), but there is
  no base firmware image available and the base validates/ signs updates, so it is **not** a usable
  code-execution path. This repo documents the protocol only; it contains no bypass.
- **Base API needs the `handset` daemon running.** On a clock/home-screen firmware where the stock
  payment app is replaced, `handset` is not started by init, so every `OsBase*` call returns `-1015`
  even though `base_status/online = 1`. Starting `handset` (the device nodes are `0666`, no root
  needed) creates `/tmp/handset_server`, but the base API still needs the rest of the stock app's
  base-init (`persist.sys.base.type` model selector + Open/Scan/Connect/Check order) — an open task.
- **Remote shell into the dock:** no realistic path found yet — the dock runs no listening network
  service (port scan of 192.168.0.11 is empty), USB-B is a transparent pipe, and BT exposes no SPP.

Observed OSAL error codes: `-1015` base unavailable (handset/init), `-1012` not connected,
`-1006` not open, `-1025` not on base.

## Files

| File | What |
|------|------|
| [`PROTOKOL.md`](PROTOKOL.md) | full reverse-engineering notes: transport, wire frame, TX builder, CRC, baud, command map, findings |
| [`libosal_exports.txt`](libosal_exports.txt) | all 324 exported libosal functions (OsPed/OsNet/OsPrn/OsPicc/OsBase/OsPort/OsModem/OsWifi/…) |
| [`baseinfo.c`](baseinfo.c) | **read-only** helper: starts `handset` if needed, then `OsBaseOpen + OsBaseInfo(buf,0x1000)` → writes the XML to `/tmp/baseinfo.xml`. Builds with `arm-linux-gnueabi-gcc -shared -nostartfiles -fPIC -fno-stack-protector -U_FORTIFY_SOURCE -o baseinfo.so baseinfo.c` |

## Status / next steps

The link transport and frame protocol are fully documented. Open items for next time:
replicate the stock app's base-init (`persist.sys.base.type`) so `OsBaseInfo` works on the home-screen
firmware, and map the exact numeric `CMD` value for each base command.
