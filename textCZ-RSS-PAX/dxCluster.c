#define FB_DEV "/dev/fb"

#define TELNET_HOST "hamalert.org"
#define TELNET_PORT 7300

//#define CALLSIGN "OK1CF" 
//#define PASSWORD "YOUR_PASSWORD_HERE" 

#define CALLSIGN "OK1VHB"
#define PASSWORD "YOUR_PASSWORD_HERE"

#define MAX_SPOTS 100
#define MAX_LEN 256

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <linux/fb.h>
#include <errno.h>
#include <netdb.h>
#include <sys/ioctl.h>

// ---------------- FONT SYSTEM (STEJNÉ JAKO RSS) ----------------
#include "fontCZ.h"

#define FONT_SIZE 1
#define LINE_WIDTH (FONT_HEIGHT * FONT_SIZE + 1)

// ---------------- BARVY ----------------
#define COLOR_BG    0x0000
#define COLOR_TITLE 0xFFE0
#define COLOR_DX    0x07E0
#define COLOR_HL    0xF800
#define COLOR_TEXT  0xFFFF

// ---------------- DEBUG ----------------
#define DBG(x) do { printf x; fflush(stdout); } while (0)

// ---------------- FRAMEBUFFER ----------------
static int fbfd;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static unsigned short *fb_ptr = NULL;

// ---------------- DX DATA ----------------
typedef struct {
    char dxCall[16];
    char freq[16];
    char spotter[32];
    char mode[8];
    char comment[64];
} spot_t;

spot_t spots[MAX_SPOTS];
int spot_count = 0;

// Priznak, ze se od posledniho prekresleni neco zmenilo
static int dirty = 1;

// ---------------- SOCKET ----------------
static int sock = -1;

// ============================================================
// FB INIT (STEJNÉ JAKO RSS)
// ============================================================
int fb_init()
{
    fbfd = open(FB_DEV, O_RDWR);
    if (fbfd < 0) { perror("fb"); return -1; }

    ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo);
    ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo);

    size_t size = finfo.line_length * vinfo.yres;

    fb_ptr = mmap(0, size, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fb_ptr == MAP_FAILED) { perror("mmap"); close(fbfd); return -1; }

    DBG(("[FB] %dx%d OK\n", vinfo.xres, vinfo.yres));
    return 0;
}

// ============================================================
// CLEAR (RGB565 SAFE)
// ============================================================
void fb_clear(uint16_t c)
{
    for (int y = 0; y < (int)vinfo.yres; y++)
    {
        uint16_t *row = (uint16_t*)((char*)fb_ptr + y * finfo.line_length);
        for (int x = 0; x < (int)vinfo.xres; x++)
            row[x] = c;
    }
}

// ============================================================
// TELNET CONNECT
// ============================================================
int connect_telnet()
{
    struct hostent *he = gethostbyname(TELNET_HOST);
    if (!he) {
        DBG(("[NET] gethostbyname failed: %s\n", hstrerror(h_errno)));
        return -1;
    }

    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) { perror("socket"); return -1; }

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(TELNET_PORT);
    sa.sin_addr = *(struct in_addr*)he->h_addr;

    DBG(("[NET] connecting to %s:%d...\n", TELNET_HOST, TELNET_PORT));

    if (connect(sock, (struct sockaddr*)&sa, sizeof(sa)) < 0) {
        perror("connect");
        close(sock);
        sock = -1;
        return -1;
    }

    DBG(("[NET] connected\n"));
    return 0;
}

// ============================================================
// Pomocná funkce – přečte a vypíše vše, co server právě poslal
// (bez blokování). Vrací počet přečtených bajtů (0 = nic nepřišlo).
// ============================================================
int drain_and_log(const char *label)
{
    char buf[1024];
    int r = recv(sock, buf, sizeof(buf) - 1, MSG_DONTWAIT);

    if (r > 0) {
        buf[r] = 0;
        DBG(("[LOGIN] %s: %s\n", label, buf));
    } else if (r == 0) {
        DBG(("[LOGIN] %s: spojeni ukonceno serverem\n", label));
    }
    // r < 0 (EAGAIN/EWOULDBLOCK) = zatim nic neprislo, to je v poradku

    return r;
}

// ============================================================
// LOGIN DX CLUSTER
// ============================================================
void login()
{
    // Uvodni banner muze prijit ve vice paketech, dame serveru chvili čas
    usleep(300000);
    drain_and_log("banner");

    send(sock, CALLSIGN "\n", strlen(CALLSIGN "\n"), 0);
    DBG(("[LOGIN] odeslana znacka: %s\n", CALLSIGN));
    usleep(500000);
    drain_and_log("po znacce");

    send(sock, PASSWORD "\n", strlen(PASSWORD "\n"), 0);
    DBG(("[LOGIN] odeslano heslo\n"));
    usleep(500000);
    drain_and_log("po hesle");

    send(sock, "sh/dx 25\n", strlen("sh/dx 25\n"), 0);
    DBG(("[LOGIN] odeslan prikaz sh/dx 25\n"));
    usleep(300000);
    drain_and_log("po sh/dx");

    DBG(("[NET] login sekvence dokoncena\n"));
}

// ============================================================
// ADD SPOT
// ============================================================
void add_spot(const char *line)
{
    if (spot_count >= MAX_SPOTS)
    {
        memmove(spots, spots + 1, sizeof(spot_t) * (MAX_SPOTS - 1));
        spot_count--;
    }

    spot_t *s = &spots[spot_count];
    memset(s, 0, sizeof(spot_t));

    // Format radku: "DX de SPOTTER: FREQ DXCALL COMMENT ... TIMEz"
    // Za spotterem je dvojtecka, kterou tady oddelime jako oddelovac.
    int matched = sscanf(line,
        "DX de %15[^:]:%15s %15s %7s %63[^\n]",
        s->spotter,
        s->freq,
        s->dxCall,
        s->mode,
        s->comment
    );

    spot_count++;
    dirty = 1;

    DBG(("[PARSE] matched=%d call=%s freq=%s spotter=%s\n",
         matched, s->dxCall, s->freq, s->spotter));
}

// ============================================================
// READ STREAM (s bufferovanim nedokoncenych radku)
// ============================================================
void read_dx()
{
    static char linebuf[4096];
    static int linelen = 0;

    if (sock < 0) return;

    char buf[2048];
    int r = recv(sock, buf, sizeof(buf), MSG_DONTWAIT);

    if (r < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            DBG(("[NET] recv chyba: %s\n", strerror(errno)));
        return;
    }
    if (r == 0) {
        DBG(("[NET] server zavrel spojeni\n"));
        close(sock);
        sock = -1;
        return;
    }

    // ochrana proti preteceni bufferu
    if (linelen + r >= (int)sizeof(linebuf)) {
        DBG(("[NET] linebuf preplnen, resetuji\n"));
        linelen = 0;
    }

    memcpy(linebuf + linelen, buf, r);
    linelen += r;
    linebuf[linelen] = 0;

    char *start = linebuf;
    char *nl;

    while ((nl = strchr(start, '\n')) != NULL)
    {
        *nl = 0;

        int len = (int)strlen(start);
        if (len > 0 && start[len - 1] == '\r')
            start[len - 1] = 0;

        if (len > 0)
            DBG(("[RX] %s\n", start));

        if (strstr(start, "DX de"))
            add_spot(start);

        start = nl + 1;
    }

    int remaining = linelen - (int)(start - linebuf);
    if (remaining > 0)
        memmove(linebuf, start, remaining);
    linelen = remaining;
    linebuf[linelen] = 0;
}

// ============================================================
// DRAW (STEJNÝ STYL JAK RSS – ROT270 FONT)
// ============================================================
void draw_ui()
{
    fb_clear(COLOR_BG);

    int x = vinfo.xres - LINE_WIDTH;
    int y = 10;

    char title[64];
    snprintf(title, sizeof(title), "DX CLUSTER LIVE (%d)", spot_count);
    draw_text_rot270(fb_ptr, title, x, y, COLOR_TITLE, FONT_SIZE);
    y += 20;

    if (spot_count == 0)
    {
        draw_text_rot270(fb_ptr, "cekam na spoty...", x, y, COLOR_TEXT, FONT_SIZE);
        return;
    }

    for (int i = spot_count - 1; i >= 0 && i > spot_count - 30; i--)
    {
        spot_t *s = &spots[i];

        char line[128];

        snprintf(line, sizeof(line),
            "%s %s %s %s",
            s->dxCall,
            s->freq,
            s->spotter,
            s->mode
        );

        uint16_t col = COLOR_DX;

        if (strstr(s->dxCall, "OK") || strstr(s->dxCall, "OM"))
            col = COLOR_HL;

        draw_text_rot270(fb_ptr, line, x, y, col, FONT_SIZE);

        y += 12;
    }
}

// ============================================================
// LOOP
// ============================================================
void run()
{
    int reconnect_wait = 0;

    while (1)
    {
        if (sock < 0)
        {
            // ztratili jsme spojeni – zkusit znovu pripojit
            DBG(("[NET] pokus o znovupripojeni...\n"));
            if (connect_telnet() == 0)
            {
                login();
                dirty = 1;
            }
            else
            {
                sleep(5);
                continue;
            }
        }

        read_dx();

        if (dirty)
        {
            draw_ui();
            dirty = 0;
        }

        usleep(150000);
    }
}

// ============================================================
// ENTRY
// ============================================================
void _init()
{
    DBG(("[START] PAX DX CLUSTER ROT270\n"));

    if (fb_init() != 0) return;
    fb_clear(COLOR_BG);

    if (connect_telnet() != 0) return;

    login();

    run();
}

int main()
{
    _init();
    return 0;
}

