# Teletext viewer for PAX S920

Shows **Czech Television teletext** pages on the **PAX S920** terminal.

`TELETEXT.c` fetches a teletext page as an image (the current Czech TV API returns
each page as WebP, `https://api-teletext.ceskatelevize.cz/pages/<CODE>/image.webp`;
an older proxy‑PNG path is kept for reference), decodes it with **stb_image**
(`stb_image.h`, public domain), converts to RGB565 and blits it to `/dev/fb`.
Page/channel navigation is from the PIN pad; one variant is also controllable over
Telnet (`TELETEXT (ovladani z telnetu).c`).

Build/run: `runTELETEXT.sh`.
