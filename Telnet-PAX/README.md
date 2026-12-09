# Telnet shell on PAX S920

A small **command-line shell over the network**: the terminal listens on
**TCP port 2323** and gives you a BusyBox shell on its own Linux, so you can
look around the file system, copy files, check the network and so on — from a
PC on the same Wi-Fi.

> It is deliberately simple and **insecure**: no password, plain text. Use it
> only on your own trusted network.

## Start

Clock menu ([HODINy-PAX](../HODINy-PAX/)) → **page 1** → **9 — TELNET server**.

The terminal screen then shows `TELNET is running on port 2323` and the
**IP address** of each network interface (use the Wi-Fi one, usually
`wlan0`). It needs the BusyBox binary at `/data/app/MAINAPP/bin/busybox`
(installed with the full WiFi update).

## Connect from a PC

```
telnet 192.168.x.x 2323
```

(Windows: enable *Telnet Client* in "Turn Windows features on or off", or use
PuTTY with connection type *Telnet*, port 2323.)

## Important: end every command with a semicolon

Type each command **with ` ;` at the end**:

```
ls -la ;
cd /data/app/MAINAPP ;
cat appinfo ;
df -h ;
ip addr ;
```

Why: this is a raw shell, not a full telnet server. The telnet program sends
Enter as two characters (CR + LF); without the semicolon the CR sticks to the
last word of your command and the shell reports "not found" or similar errors.
The ` ;` ends the command before that stray character.

## Ending the session

* type `exit ;`, or
* press **Ctrl + ]** and then type `close` at the `telnet>` prompt.

The server accepts **one connection per start**. To connect again, launch
*TELNET server* from the clock menu again.

## Tips

* The `PATH` already contains `/data/app/MAINAPP/bin` (BusyBox applets) and
  `/data/app/MAINAPP`.
* Commands that need a full-screen terminal (`vi`, `top`) don't work well over
  this raw connection; use `cat`, `ls`, `ps`, `df`, `ifconfig` and other
  simple commands.
