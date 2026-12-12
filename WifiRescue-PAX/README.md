# PAX WiFi Rescue (browser flasher)

A single self-contained web page that **re-flashes a bricked / half-updated PAX S920
straight from the browser** over the USB serial port — no Python, no drivers,
no install. Plug the terminal into a Windows/macOS/Linux computer, open the page
in Chrome or Edge, click one button.

It pushes two rescue files to the terminal over ADB and reboots it; the terminal
then pulls the rest of the system over WiFi by itself:

| File | Destination on terminal |
|------|-------------------------|
| `wifi.so` | `/data/app/MAINAPP/lib/libosal.so` |
| `L` | `/data/app/MAINAPP/Loader` |

Both files are embedded in the HTML (base64), so the page is fully offline once loaded.

## How it works

The PAX exposes an **ADB daemon over the USB CDC-ACM serial line** (115200 8N1,
no flow control) and, on these decommissioned units, it does **not** require ADB
authentication. The page speaks the ADB wire protocol directly with the
[Web Serial API](https://developer.mozilla.org/docs/Web/API/Web_Serial_API):
`CNXN` handshake → open the `sync:` service → `SEND`/`DATA`/`DONE` each file →
open `reboot:`. It is the browser equivalent of the two `client.py ... push`
commands in `wifiRESCUE.sh`.

## Use it

1. Host `pax_rescue.html` over **https** (GitHub Pages, or any https host).
   Web Serial does **not** work from `file://`.
2. Open it in **Chrome or Edge** (desktop). Firefox/Safari have no Web Serial.
3. Plug the PAX into the computer with USB and power it on.
4. Click **Připojit a opravit**, pick the PAX port (COMx on Windows), wait for
   **HOTOVO**, let the terminal reboot. It finishes over WiFi.

### Publishing on GitHub Pages

Repo **Settings → Pages →** deploy from branch `main`, folder `/` (root). The page
is then at `…/WifiRescue-PAX/pax_rescue.html`. (A private repo needs a plan that
allows Pages, or use any other https host.)

## Notes / limits

- Chromium-based browsers only (Web Serial). Tested target: Chrome/Edge on Windows.
- Needs the terminal's ADB to be reachable over serial (as the stock `client.py`
  flow already uses). If a device requires ADB auth, the page reports it and stops
  (these units don't).
- Only touches the two files above, then reboots — nothing is wiped.
