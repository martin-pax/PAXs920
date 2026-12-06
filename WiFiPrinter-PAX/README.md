# WiFi printing on PAX S920

Lets the **PAX S920** terminal's built‑in thermal printer be driven over the
network instead of the usual host link.

* **`wifiprinter/`** — `wifi.c` opens a TCP socket and feeds incoming data to the
  printer (raw / ESC‑POS style), with a small status UI (`wifiLCD.c`).
* **`wifiIPP/`** — `wifiIPP.c` speaks a minimal **IPP** (Internet Printing
  Protocol, port 631) server so the terminal appears as a network printer to
  normal clients.

Fonts: `FreeSans15pt8b.h`. Build with `prelozWIFIprinter.sh`. `(printOK).c`
variants are earlier working versions kept for reference.
