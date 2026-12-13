# WiFi printing on PAX S920

Lets the **PAX S920** terminal's built‑in thermal printer be driven over the
network instead of the usual host link.

* **`wifiprinter/`** — `wifi.c` opens a TCP socket and feeds incoming data to the
  printer (raw / ESC‑POS style), with a small status UI (`wifiLCD.c`).
* **`wifiIPP/`** — `wifiIPP.c` speaks a minimal **IPP** (Internet Printing
  Protocol, port 631) server so the terminal appears as a network printer to
  normal clients.

## User guide

**Raw printing (port 9100)** – clock → menu page 3 → **7 WIFIprinter**. The
screen shows `IBM 9-PIN printer`, the PAX's IP address and `port 9100 READY`.
Anything sent to that port is printed on the thermal printer:

```
printf 'Hello from my PC\n' | nc <PAX-IP> 9100
```

On a PC you can also add it as a network printer of type *raw / AppSocket /
JetDirect* at `<PAX-IP>:9100` with a generic text or IBM/Epson 9‑pin driver.

**IPP (port 631)** – `wifiIPP.c` makes the PAX look like an IPP network
printer: add `ipp://<PAX-IP>:631/` on the PC (text jobs; Czech characters are
converted to the printer's code page).

Fonts: `FreeSans15pt8b.h`. Build with `prelozWIFIprinter.sh`. `(printOK).c`
variants are earlier working versions kept for reference.
