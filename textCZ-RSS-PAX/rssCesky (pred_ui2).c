// rssCesky.c – RSS ctecka pres HTTP proxy, cesky font, displej na vysku (ROT270)
//
// Ovladani:
//   menu zdroju : 2/8 (sipky) vyber, 4/6 o stranku, 5/ENTER otevrit, 0/X konec
//                 polozka "Help" = navod v anglictine
//   cteni       : 2/8 radek, 4/6 stranka, 5/ENTER pauza, 0/Backspace menu, X konec
//
// Build: prelozit.sh  (arm-none-eabi-gcc -shared -fPIC -nostartfiles ...)

#define FB_DEV "/dev/fb"
#define PROXY_IP "90.181.7.141"
#define PROXY_PORT 64080
#define RSS_FILE "/tmp/rss.xml"
#define MAX_ITEMS 60
#define MAX_LEN 512
#define MAX_XML (512 * 1024)

#include <stdio.h>
#include <sys/mman.h>
#include <iconv.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <netdb.h>

#include "fontCZ.h"
int web_get(const char *url, const char *outfile, char *err, int errlen);   // https_get.c

#define COLOR_YELLOW 0xFFE0
#define COLOR_WHITE  0xFFFF
#define COLOR_RED    0xF800
#define COLOR_GREEN  0x07E0
#define COLOR_GRAY   0x8410
#define COLOR_DGRAY  0x39E7
#define COLOR_CYAN   0x07FF
#define COLOR_SEL_BG 0x0010     // tmave modra

// ------------------------------------------------------------
// Zdroje RSS (vsechny overene 12/2026: UTF-8, RSS 2.0)
// URL se posila proxy jako ?url=...  -> nesmi obsahovat '&'
// ------------------------------------------------------------
// url == NULL -> nadpis sekce; url == FEED_HELP -> obrazovka s navodem
typedef struct { const char *name; const char *url; } feed_t;
#define FEED_HELP "help"
static const feed_t FEEDS[] = {
    { "Help - how to use (English)", FEED_HELP },
    { "--- Cesky ---",     NULL },
    { "Spectristi (ZX)",   "https://spectristi.i-logout.cz/rss.php" },
    { "Novinky.cz",        "https://api-web.novinky.cz/v1/timelines/62baab43a1bac57b7436dc07?xml=rss" },
    { "iROZHLAS",          "https://www.irozhlas.cz/rss/irozhlas" },
    { "CT24 hlavni zpravy","https://ct24.ceskatelevize.cz/rss/hlavni-zpravy" },
    { "Seznam Zpravy",     "https://www.seznamzpravy.cz/rss" },
    { "Aktualne.cz",       "https://www.aktualne.cz/rss/" },
    { "iDNES zpravodaj",   "https://servis.idnes.cz/rss.aspx?c=zpravodaj" },
    { "Denik.cz",          "https://www.denik.cz/rss/zpravy.html" },
    { "Sport.cz",          "https://www.sport.cz/rss" },
    { "E15 ekonomika",     "https://www.e15.cz/rss" },
    { "Zive.cz",           "https://www.zive.cz/rss/sc-47/" },
    { "Root.cz",           "https://www.root.cz/rss/clanky/" },
    { "Lupa.cz",           "https://www.lupa.cz/rss/clanky/" },
    { "OSEL.cz veda",      "https://www.osel.cz/rss/rss.php" },
    { "--- English ---",   NULL },
    { "BBC News",          "https://feeds.bbci.co.uk/news/rss.xml" },
    { "BBC World",         "https://feeds.bbci.co.uk/news/world/rss.xml" },
    { "BBC Technology",    "https://feeds.bbci.co.uk/news/technology/rss.xml" },
    { "The Guardian World","https://www.theguardian.com/world/rss" },
    { "NPR News",          "https://feeds.npr.org/1001/rss.xml" },
    { "Al Jazeera",        "https://www.aljazeera.com/xml/rss/all.xml" },
    { "Ars Technica",      "https://feeds.arstechnica.com/arstechnica/index" },
    { "--- Polski ---",    NULL },
    { "TVN24 najnowsze",   "https://tvn24.pl/najnowsze.xml" },
    { "Polsat News",       "https://www.polsatnews.pl/rss/wszystkie.xml" },
    { "RMF24",             "https://www.rmf24.pl/feed" },
    { "Onet Wiadomosci",   "https://wiadomosci.onet.pl/.feed" },
    { "Interia Wydarzenia","https://wydarzenia.interia.pl/feed" },
    { "Bankier.pl",        "https://www.bankier.pl/rss/wiadomosci.xml" },
};
#define NFEEDS ((int)(sizeof(FEEDS) / sizeof(FEEDS[0])))

typedef struct {
    char title[MAX_LEN];
    char description[MAX_LEN];
} rss_item_t;

rss_item_t g_items[MAX_ITEMS];
int g_item_count = 0;

static int fbfd = -1;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static unsigned short *fb_ptr = NULL;

static inline void FL(void){ fflush(stdout); }

// ------------------------------------------------------------
// Framebuffer
// ------------------------------------------------------------
int fb_init(void) {
    fbfd = open(FB_DEV, O_RDWR);
    if (fbfd < 0) { perror("open fb"); return -1; }
    if (ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) < 0) { perror("FBIOGET_FSCREENINFO"); return -1; }
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) < 0) { perror("FBIOGET_VSCREENINFO"); return -1; }
    size_t fb_size = finfo.line_length * vinfo.yres;
    fb_ptr = mmap(0, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fb_ptr == MAP_FAILED) { perror("mmap"); fb_ptr = NULL; return -1; }
    printf("[INFO] FB %ux%u %u bpp\n", vinfo.xres, vinfo.yres, vinfo.bits_per_pixel); FL();
    return 0;
}

// ------------------------------------------------------------
// Stazeni pres HTTP proxy (proxy vraci HTTP/1.0, bez chunkovani)
// ------------------------------------------------------------
int download_rss_via_proxy(const char *rss_url, const char *outfile)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); return -1; }
    struct timeval to = { 15, 0 };                    // at to nevisi vecne
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof(to));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof(to));

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(PROXY_PORT);
    if (inet_pton(AF_INET, PROXY_IP, &sa.sin_addr) != 1) { perror("inet_pton"); close(s); return -1; }
    if (connect(s, (struct sockaddr*)&sa, sizeof(sa)) < 0) { perror("connect"); close(s); return -1; }

    char req[1024];
    snprintf(req, sizeof(req), "GET /?url=%s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", rss_url, PROXY_IP);
    send(s, req, strlen(req), 0);

    FILE *f = fopen(outfile, "wb");
    if (!f) { perror("fopen"); close(s); return -1; }

    char buf[4096];
    int header = 1, hdr_pos = 0;
    long body = 0;
    const char *delim = "\r\n\r\n";

    while (1) {
        ssize_t r = recv(s, buf, sizeof(buf), 0);
        if (r <= 0) break;
        int start = 0;
        if (header) {
            for (int i = 0; i < r; i++) {
                if (buf[i] == delim[hdr_pos]) {
                    if (++hdr_pos == 4) { header = 0; start = i + 1; break; }
                } else {
                    hdr_pos = (buf[i] == '\r') ? 1 : 0;
                }
            }
            if (header) continue;
        }
        fwrite(buf + start, 1, r - start, f);
        body += r - start;
    }
    fclose(f);
    close(s);
    printf("[INFO] stazeno %ld B z %s\n", body, rss_url); FL();
    return body > 0 ? 0 : -1;
}

// ------------------------------------------------------------
// Cisteni textu: CDATA, HTML entity, HTML tagy, typograficke znaky
// ------------------------------------------------------------
static int put_utf8(char *o, unsigned cp) {
    if (cp < 0x80)  { o[0] = cp; return 1; }
    if (cp < 0x800) { o[0] = 0xC0 | (cp >> 6); o[1] = 0x80 | (cp & 63); return 2; }
    if (cp < 0x10000) { o[0] = 0xE0 | (cp >> 12); o[1] = 0x80 | ((cp >> 6) & 63); o[2] = 0x80 | (cp & 63); return 3; }
    o[0] = 0xF0 | (cp >> 18); o[1] = 0x80 | ((cp >> 12) & 63); o[2] = 0x80 | ((cp >> 6) & 63); o[3] = 0x80 | (cp & 63); return 4;
}

// 1) odstrani CDATA obal a dekoduje entity (vc. &#NNN; &#xHH;) -> UTF-8
static void decode_entities(const char *in, char *out, size_t out_size)
{
    static const struct { const char *e; unsigned cp; } N[] = {
        {"amp",'&'}, {"quot",'"'}, {"apos",'\''}, {"lt",'<'}, {"gt",'>'}, {"nbsp",' '},
        {"hellip",0x2026}, {"ndash",'-'}, {"mdash",'-'}, {"bdquo",'"'}, {"ldquo",'"'},
        {"rdquo",'"'}, {"lsquo",'\''}, {"rsquo",'\''}, {"sbquo",'\''}, {"laquo",'"'}, {"raquo",'"'},
    };
    size_t o = 0;
    while (*in && o + 5 < out_size) {
        if (!strncmp(in, "<![CDATA[", 9)) { in += 9; continue; }
        if (!strncmp(in, "]]>", 3))       { in += 3; continue; }
        if (*in == '&') {
            const char *semi = strchr(in, ';');
            if (semi && semi - in < 10) {
                unsigned cp = 0; int ok = 0;
                if (in[1] == '#') {
                    cp = (in[2] == 'x' || in[2] == 'X') ? strtoul(in + 3, NULL, 16) : strtoul(in + 2, NULL, 10);
                    ok = cp > 0;
                } else {
                    for (unsigned k = 0; k < sizeof(N)/sizeof(N[0]); k++)
                        if ((size_t)(semi - in - 1) == strlen(N[k].e) && !strncmp(in + 1, N[k].e, semi - in - 1)) { cp = N[k].cp; ok = 1; break; }
                }
                if (ok) { o += put_utf8(out + o, cp); in = semi + 1; continue; }
            }
        }
        out[o++] = *in++;
    }
    out[o] = 0;
}

// 2) odstrani HTML tagy, prevede typografii na ASCII, slouci mezery
static void strip_and_simplify(const char *in, char *out, size_t out_size)
{
    static const struct { const char *from, *to; } R[] = {
        {"\xE2\x80\xA6","..."},                                                // …
        {"\xE2\x80\x9C","\""}, {"\xE2\x80\x9D","\""}, {"\xE2\x80\x9E","\""},  // “ ” „
        {"\xE2\x80\x98","'"}, {"\xE2\x80\x99","'"}, {"\xE2\x80\x9A","'"},     // ‘ ’ ‚
        {"\xE2\x80\x93","-"}, {"\xE2\x80\x94","-"}, {"\xE2\x88\x92","-"},     // – — −
        {"\xE2\x80\xA2","-"},                                                  // •
        {"\xC2\xA0"," "}, {"\xE2\x80\xAF"," "}, {"\xE2\x80\x89"," "},         // ruzne mezery
        {"\xC2\xAB","\""}, {"\xC2\xBB","\""},                                  // « »
        {"\xE2\x80\xB9","'"}, {"\xE2\x80\xBA","'"},                            // ‹ ›
        {"\xE2\x80\x90","-"}, {"\xE2\x80\x91","-"},                            // ‐ ‑ (Wi‑Fi)
        {"\xE2\x86\x92","->"}, {"\xE2\x86\x90","<-"}, {"\xE2\x9E\xA1","->"},  // → ← ➡
        {"\xE2\x82\xAC","EUR"}, {"\xE2\x84\xA2","TM"},                         // € ™
        {"\xE2\x80\x8B",""}, {"\xE2\x81\xA0",""}, {"\xEF\xBB\xBF",""},      // neviditelne
        {"\xEF\xB8\x8F",""}, {"\xE2\x80\x8D",""},                              // emoji modifikatory
        {"\xE2\x9D\xA4",""}, {"\xE2\x9C\x85",""},                              // ❤ ✅
    };
    size_t o = 0;
    int space = 1;                                  // na zacatku mezery zahodit
    while (*in && o + 4 < out_size) {
        if (*in == '<') {                           // HTML tag -> mezera
            const char *e = strchr(in, '>');
            if (e) { in = e + 1; if (!space) { out[o++] = ' '; space = 1; } continue; }
        }
        const char *rep = NULL; size_t n = 0;
        for (unsigned k = 0; k < sizeof(R)/sizeof(R[0]); k++) {
            n = strlen(R[k].from);
            if (!strncmp(in, R[k].from, n)) { rep = R[k].to; break; }
        }
        if (!rep && (unsigned char)*in >= 0xF0) {    // emoji a vlajky (4 bajty) -> vynechat
            in++;
            while (((unsigned char)*in & 0xC0) == 0x80) in++;
            continue;
        }
        if (rep) { in += n; } else { static char one[2]; one[0] = *in++; one[1] = 0; rep = one; }
        for (; *rep && o + 1 < out_size; rep++) {
            char c = *rep;
            if (c == '\n' || c == '\r' || c == '\t') c = ' ';
            if (c == ' ') { if (space) continue; space = 1; } else space = 0;
            out[o++] = c;
        }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = 0;
}

// 3) UTF-8 -> ISO-8859-2; nepreveditelny znak -> '?' a pokracuje se dal
void utf8_to_iso8859_2(const char *in, char *out, size_t out_size)
{
    static char t1[MAX_LEN * 8], t2[MAX_LEN * 8];
    decode_entities(in, t1, sizeof(t1));
    strip_and_simplify(t1, t2, sizeof(t2));

    char *input_ptr = t2;
    size_t input_size = strlen(t2);
    char *output_ptr = out;
    size_t output_left = out_size - 1;

    iconv_t conv = iconv_open("ISO-8859-2", "UTF-8");
    if (conv == (iconv_t)-1) { perror("iconv_open"); snprintf(out, out_size, "%s", t2); return; }

    while (input_size > 0 && output_left > 0) {
        if (iconv(conv, &input_ptr, &input_size, &output_ptr, &output_left) != (size_t)-1) break;
        if (errno == EILSEQ || errno == EINVAL) {
            unsigned char c = (unsigned char)*input_ptr;
            size_t skip = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
            if (skip > input_size) skip = input_size;
            input_ptr += skip; input_size -= skip;
            *output_ptr++ = '?'; output_left--;
        } else break;                                   // E2BIG – plny vystup
    }
    *output_ptr = 0;
    iconv_close(conv);
}

// ------------------------------------------------------------
// Parsovani RSS: cely soubor do pameti, polozky <item>...</item>,
// tagy mohou byt pres vice radku, s CDATA i s atributy
// ------------------------------------------------------------
static int tag_text(const char *from, const char *to, const char *tag, char *out, size_t out_size)
{
    char open1[32], close1[32];
    snprintf(open1, sizeof(open1), "<%s", tag);
    snprintf(close1, sizeof(close1), "</%s>", tag);
    const char *p = from;
    while ((p = strstr(p, open1)) && p < to) {
        char c = p[strlen(open1)];
        if (c == '>' || c == ' ' || c == '\t' || c == '\n' || c == '\r') break;   // ne <titleX>
        p++;
    }
    out[0] = 0;
    if (!p || p >= to) return 0;
    const char *gt = strchr(p, '>');
    if (!gt || gt >= to) return 0;
    if (gt[-1] == '/') return 0;                        // <description/>
    const char *e = strstr(gt + 1, close1);
    if (!e || e > to) return 0;
    size_t n = e - (gt + 1);
    if (n >= out_size) n = out_size - 1;
    memcpy(out, gt + 1, n);
    out[n] = 0;
    return 1;
}

void parse_rss_titles(const char *file)
{
    g_item_count = 0;
    FILE *f = fopen(file, "rb");
    if (!f) { perror("fopen RSS"); return; }
    char *xml = malloc(MAX_XML + 1);
    if (!xml) { fclose(f); return; }
    size_t n = fread(xml, 1, MAX_XML, f);
    xml[n] = 0;
    fclose(f);

    static char t[MAX_LEN * 8], d[MAX_LEN * 8];
    const char *p = xml;
    while (g_item_count < MAX_ITEMS) {
        const char *it = strstr(p, "<item");
        while (it && it[5] != '>' && it[5] != ' ') it = strstr(it + 5, "<item");
        if (!it) break;
        const char *end = strstr(it, "</item>");
        if (!end) end = xml + n;
        tag_text(it, end, "title", t, sizeof(t));
        tag_text(it, end, "description", d, sizeof(d));
        if (t[0] || d[0]) {
            utf8_to_iso8859_2(t, g_items[g_item_count].title, MAX_LEN);
            utf8_to_iso8859_2(d, g_items[g_item_count].description, MAX_LEN);
            g_item_count++;
        }
        p = end;
    }
    free(xml);
    printf("[INFO] Naparsovano polozek: %d\n", g_item_count); FL();
}

// ------------------------------------------------------------
// Kresleni: logicky displej na vysku 240x320 -> zalozni buffer -> FB
// ------------------------------------------------------------
#define SCR_W 240
#define SCR_H 320
#define ROW_H 9                        // vyska radku (font 7 + mezera)
#define COL_W (FONT_WIDTH + 1)         // 6 px na znak
#define MARGIN_X 3
#define TXT_COLS ((SCR_W - 2 * MARGIN_X) / COL_W)   // 39 znaku
#define TOP_Y 4
#define STATUS_H 12
#define VIS_ROWS ((SCR_H - TOP_Y - STATUS_H) / ROW_H)
#define MAX_ROWS 1500

static unsigned short g_back[SCREEN_WIDTH * SCREEN_HEIGHT];

static inline void back_pixel(int x, int y, unsigned short c) {
    if (x < 0 || x >= SCR_W || y < 0 || y >= SCR_H) return;
    g_back[x * SCREEN_WIDTH + (SCREEN_WIDTH - 1 - y)] = c;
}
static void back_fill(int x0, int y0, int w, int h, unsigned short c) {
    for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) back_pixel(x, y, c);
}
static void back_text(const char *t, int x, int y, unsigned short color) {
    for (; *t; t++, x += COL_W) {
        const unsigned char *glyph = font + ((unsigned char)*t * FONT_WIDTH);
        for (int i = 0; i < FONT_WIDTH; i++)
            for (int j = 0; j < FONT_HEIGHT; j++)
                if (glyph[i] & (1 << j)) back_pixel(x + i, y + j, color);
    }
}
static void back_flush(void) {
    if (fb_ptr) memcpy(fb_ptr, g_back, sizeof(g_back));
}

// stavovy radek: vlevo hodiny, vpravo text
static void draw_status(const char *right, unsigned short rcolor) {
    int sy = SCR_H - STATUS_H;
    back_fill(0, sy, SCR_W, STATUS_H, 0);
    back_fill(0, sy, SCR_W, 1, COLOR_DGRAY);
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    char clk[8];
    snprintf(clk, sizeof(clk), "%02d:%02d", tmv.tm_hour, tmv.tm_min);
    back_text(clk, MARGIN_X, sy + 3, COLOR_CYAN);
    int x = SCR_W - MARGIN_X - (int)strlen(right) * COL_W;
    back_text(right, x, sy + 3, rcolor);
}

// jednoducha zprava pres celou obrazovku
static void show_message(const char *l1, const char *l2, unsigned short color) {
    memset(g_back, 0, sizeof(g_back));
    back_text(l1, MARGIN_X, 140, COLOR_YELLOW);
    if (l2) back_text(l2, MARGIN_X, 155, color);
    draw_status("", 0);
    back_flush();
}

// ------------------------------------------------------------
// Vstupy: keypad (vlastni scancody) + USB klavesnice (linux KEY_*)
// ------------------------------------------------------------
#define PAD_SC_2 3
#define PAD_SC_4 5
#define PAD_SC_5 6
#define PAD_SC_6 7
#define PAD_SC_8 9
#define PAD_SC_0 11
#define PAD_SC_ENTER 28
#define PAD_SC_ESC 223

enum { IN_NONE, IN_UP, IN_DOWN, IN_PGUP, IN_PGDN, IN_OK, IN_MENU, IN_EXIT };

static int map_key(int code) {
    switch (code) {
        case PAD_SC_2: case KEY_UP:       return IN_UP;
        case PAD_SC_8: case KEY_DOWN:     return IN_DOWN;
        case PAD_SC_4: case KEY_PAGEUP:   case KEY_LEFT:  return IN_PGUP;
        case PAD_SC_6: case KEY_PAGEDOWN: case KEY_RIGHT: return IN_PGDN;
        case PAD_SC_5: case PAD_SC_ENTER: case KEY_SPACE: case KEY_KPENTER: return IN_OK;
        case PAD_SC_0: case KEY_BACKSPACE: case KEY_M:    return IN_MENU;
        case PAD_SC_ESC: case KEY_Q: case KEY_ESC:        return IN_EXIT;
    }
    return IN_NONE;
}

#define MAX_IN 10
static int g_infd[MAX_IN], g_nin = 0;

// /dev/keypad je symlink na nektery /dev/input/eventN -> ten uz podruhe neotvirat,
// jinak by se kazdy stisk precetl dvakrat
static void dev_resolve(const char *link, char *out, size_t out_size) {
    char t[64]; int n = readlink(link, t, sizeof(t) - 1);
    if (n <= 0) { out[0] = 0; return; }
    t[n] = 0;
    if (t[0] == '/') snprintf(out, out_size, "%s", t);
    else snprintf(out, out_size, "/dev/%s", t);
}

static void input_open_all(void) {
    char kp[64];
    dev_resolve("/dev/keypad", kp, sizeof(kp));
    int k = open("/dev/keypad", O_RDONLY | O_NONBLOCK);
    if (k >= 0) g_infd[g_nin++] = k;
    for (int n = 0; n < 8 && g_nin < MAX_IN; n++) {
        char p[32]; snprintf(p, sizeof(p), "/dev/input/event%d", n);
        if (!strcmp(p, kp)) continue;
        if (k >= 0 && !kp[0] && n < 4) continue;      // bez symlinku: event0-3 = keypad/tp
        int fd = open(p, O_RDONLY | O_NONBLOCK);
        if (fd >= 0) g_infd[g_nin++] = fd;
    }
    printf("[INFO] vstupnich zarizeni: %d\n", g_nin); FL();
}
static void input_close_all(void) {
    for (int i = 0; i < g_nin; i++) close(g_infd[i]);
    g_nin = 0;
}
static void input_drain(void) {
    struct input_event ev;
    for (int i = 0; i < g_nin; i++) while (read(g_infd[i], &ev, sizeof(ev)) == sizeof(ev)) ;
}

// ceka max timeout_ms na klavesu; vraci IN_*
static int input_wait(int timeout_ms) {
    struct pollfd pfd[MAX_IN];
    for (int i = 0; i < g_nin; i++) { pfd[i].fd = g_infd[i]; pfd[i].events = POLLIN; pfd[i].revents = 0; }
    if (g_nin == 0) { usleep(timeout_ms * 1000); return IN_NONE; }
    if (poll(pfd, g_nin, timeout_ms) <= 0) return IN_NONE;
    int res = IN_NONE;
    for (int i = 0; i < g_nin; i++) {
        if (!(pfd[i].revents & POLLIN)) continue;
        struct input_event ev;
        while (read(pfd[i].fd, &ev, sizeof(ev)) == sizeof(ev)) {
            if (ev.type != EV_KEY || ev.value == 0) continue;     // 1 = stisk, 2 = autorepeat
            int m = map_key(ev.code);
            if (ev.value == 2 && m != IN_UP && m != IN_DOWN && m != IN_PGUP && m != IN_PGDN) continue;
            if (m != IN_NONE && res == IN_NONE) {
                res = m;
                printf("[KEY] code %d -> %d\n", ev.code, m); FL();
            }
        }
    }
    return res;
}

static long now_ms(void) {
    struct timeval tv; gettimeofday(&tv, NULL);      // clock_gettime je na stare glibc v librt
    return tv.tv_sec * 1000L + tv.tv_usec / 1000;
}

// ------------------------------------------------------------
// Menu zdroju
// ------------------------------------------------------------
#ifndef INPUT_MENU
#define INPUT_MENU input_wait
#endif
#define MENU_Y0 26
#define MENU_RH 14
#define MENU_ROWS ((SCR_H - MENU_Y0 - STATUS_H - 2) / MENU_RH)

static int menu_step(int sel, int dir) {            // dalsi vybiratelna polozka
    for (int k = 0; k < NFEEDS; k++) {
        sel = (sel + dir + NFEEDS) % NFEEDS;
        if (FEEDS[sel].url) return sel;
    }
    return sel;
}

static int source_menu(int sel)
{
    static int first = 0;                           // prvni zobrazeny radek
    input_drain();
    for (;;) {
        if (sel < first) first = sel;
        if (sel >= first + MENU_ROWS) first = sel - MENU_ROWS + 1;
        if (first > 0 && !FEEDS[first - 1].url && sel == first) first--;   // ukaz i nadpis sekce

        memset(g_back, 0, sizeof(g_back));
        back_text("RSS ctecka / RSS reader", MARGIN_X, 8, COLOR_RED);
        back_fill(0, 20, SCR_W, 1, COLOR_DGRAY);
        for (int r = 0; r < MENU_ROWS && first + r < NFEEDS; r++) {
            int i = first + r, y = MENU_Y0 + r * MENU_RH + 3;
            if (!FEEDS[i].url) { back_text(FEEDS[i].name, MARGIN_X, y, COLOR_CYAN); continue; }
            if (i == sel) back_fill(0, y - 3, SCR_W, MENU_RH - 1, COLOR_SEL_BG);
            char line[48];
            snprintf(line, sizeof(line), "%c %s", i == sel ? '>' : ' ', FEEDS[i].name);
            back_text(line, MARGIN_X + 4, y, i == sel ? COLOR_YELLOW : COLOR_WHITE);
        }
        // posuvnik vpravo
        if (NFEEDS > MENU_ROWS) {
            int h = SCR_H - MENU_Y0 - STATUS_H - 4;
            int bh = h * MENU_ROWS / NFEEDS, by = MENU_Y0 + h * first / NFEEDS;
            back_fill(SCR_W - 2, by, 2, bh, COLOR_GRAY);
        }
        draw_status("2/8 5=OK 0=konec", COLOR_GREEN);
        back_flush();

        switch (INPUT_MENU(1000)) {                     // 1 s = obcas prekreslit hodiny
            case IN_UP:   sel = menu_step(sel, -1); break;
            case IN_DOWN: sel = menu_step(sel, +1); break;
            case IN_PGUP: for (int k = 0; k < MENU_ROWS - 2; k++) { int n = menu_step(sel, -1); if (n > sel) break; sel = n; } break;
            case IN_PGDN: for (int k = 0; k < MENU_ROWS - 2; k++) { int n = menu_step(sel, +1); if (n < sel) break; sel = n; } break;
            case IN_OK:   return sel;
            case IN_EXIT: case IN_MENU: return -1;      // 0 v menu = zpet do hodin
        }
    }
}

// ------------------------------------------------------------
// Navod (anglicky) - zobrazi se stejnym prohlizecem jako zpravy
// ------------------------------------------------------------
static void load_help(void) {
    static const char *H[][2] = {
        { "RSS READER - HOW TO USE",
          "Reads news headlines from the internet (RSS feeds) and shows them on the PAX screen. "
          "The feed is downloaded via an HTTP proxy, so Wi-Fi must be connected." },
        { "SOURCE MENU",
          "Keys 2 / 8 (or arrow up / down) move the cursor. Keys 4 / 6 (PgUp / PgDn) jump by a page. "
          "Key 5 or the green ENTER key opens the selected source. "
          "Key 0 or the red X key returns to the clock. "
          "Sources are grouped by language: Czech, English and Polish." },
        { "READING NEWS",
          "Headlines are yellow, the article summary is white. The text scrolls slowly by itself; "
          "at the end it waits a moment and starts again from the top." },
        { "KEYS WHILE READING",
          "2 / 8 (arrows): one line up / down. 4 / 6 (PgUp / PgDn): one page up / down. "
          "After manual scrolling the automatic scrolling pauses for 8 seconds. "
          "5 or green ENTER (space): pause / continue. "
          "0 (Backspace): back to the source menu. "
          "Red X (Q, Esc): exit to the clock." },
        { "STATUS BAR",
          "Bottom left: current time. Bottom right: key hints and how far you have read in percent. "
          "PAUSE is shown in red while auto-scrolling is stopped." },
        { "USB KEYBOARD",
          "An external USB keyboard works as well: arrows, PgUp / PgDn, Enter or Space, Backspace, Esc or Q." },
        { "TROUBLESHOOTING",
          "\"CHYBA proxy\" means the feed could not be downloaded - check Wi-Fi and try again or pick another source. "
          "\"zadne RSS polozky\" means the feed was empty or in an unsupported format." },
    };
    g_item_count = 0;
    for (unsigned i = 0; i < sizeof(H)/sizeof(H[0]) && g_item_count < MAX_ITEMS; i++) {
        snprintf(g_items[g_item_count].title, MAX_LEN, "%s", H[i][0]);
        snprintf(g_items[g_item_count].description, MAX_LEN, "%s", H[i][1]);
        g_item_count++;
    }
}

// ------------------------------------------------------------
// Cteni: zalomene radky, auto-rolovani, rucni rolovani
// ------------------------------------------------------------
#define AUTO_STEP_MS 700               // auto-rolovani: 1 radek za 0.7 s
#define MANUAL_HOLD_MS 8000            // po rucnim rolovani pauza auto-rolovani
#define END_HOLD_MS 4000               // na zacatku/konci seznamu chvili pockat

typedef struct { char txt[TXT_COLS + 1]; unsigned short color; } row_t;
static row_t g_rows[MAX_ROWS];
static int g_nrows = 0;

static void rows_add(const char *s, int len, unsigned short color) {
    if (g_nrows >= MAX_ROWS) return;
    if (len > TXT_COLS) len = TXT_COLS;
    memcpy(g_rows[g_nrows].txt, s, len);
    g_rows[g_nrows].txt[len] = 0;
    g_rows[g_nrows].color = color;
    g_nrows++;
}

// zalomeni po slovech na TXT_COLS znaku
static void rows_wrap(const char *s, unsigned short color) {
    while (*s == ' ') s++;
    while (*s) {
        int n = strlen(s);
        if (n <= TXT_COLS) { rows_add(s, n, color); return; }
        int cut = TXT_COLS;
        while (cut > 0 && s[cut] != ' ') cut--;
        if (cut == 0) cut = TXT_COLS;           // dlouhe slovo - natvrdo
        rows_add(s, cut, color);
        s += cut;
        while (*s == ' ') s++;
    }
}

static void build_rows(void) {
    g_nrows = 0;
    for (int i = 0; i < g_item_count; i++) {
        rows_wrap(g_items[i].title, COLOR_YELLOW);
        rows_wrap(g_items[i].description, COLOR_WHITE);
        rows_add("", 0, COLOR_WHITE);           // mezera mezi zpravami
    }
}

static void render_view(int top, int paused) {
    memset(g_back, 0, sizeof(g_back));
    for (int r = 0; r < VIS_ROWS && top + r < g_nrows; r++)
        back_text(g_rows[top + r].txt, MARGIN_X, TOP_Y + r * ROW_H, g_rows[top + r].color);
    char st[40];
    int maxtop = g_nrows > VIS_ROWS ? g_nrows - VIS_ROWS : 0;
    int pct = maxtop ? top * 100 / maxtop : 100;
    snprintf(st, sizeof(st), "%s0 menu X konec %3d%%", paused ? "PAUZA " : "", pct);
    draw_status(st, paused ? COLOR_RED : COLOR_GREEN);
    back_flush();
}

// vraci IN_MENU nebo IN_EXIT
int start_scrolling(void)
{
    build_rows();
    printf("[INFO] radku: %d, viditelnych: %d\n", g_nrows, VIS_ROWS); FL();
    input_drain();

    int maxtop = g_nrows > VIS_ROWS ? g_nrows - VIS_ROWS : 0;
    int top = 0, paused = 0;
    long next_auto = now_ms() + END_HOLD_MS;      // nejdriv chvili nechat prvni stranku

    for (;;) {
        render_view(top, paused);
        long t = now_ms();
        int wait = paused ? 1000 : (int)(next_auto - t);
        if (wait < 0) wait = 0;
        if (wait > 1000) wait = 1000;             // hodiny ve stavovem radku
        int in = input_wait(wait);
        t = now_ms();

        switch (in) {
            case IN_EXIT: case IN_MENU: return in;
            case IN_UP:   if (top > 0) top--;                  next_auto = t + MANUAL_HOLD_MS; break;
            case IN_DOWN: if (top < maxtop) top++;             next_auto = t + MANUAL_HOLD_MS; break;
            case IN_PGUP: top -= VIS_ROWS - 1; if (top < 0) top = 0;          next_auto = t + MANUAL_HOLD_MS; break;
            case IN_PGDN: top += VIS_ROWS - 1; if (top > maxtop) top = maxtop; next_auto = t + MANUAL_HOLD_MS; break;
            case IN_OK:   paused = !paused; next_auto = t + AUTO_STEP_MS; break;
            default:
                if (!paused && t >= next_auto) {
                    if (top < maxtop) { top++; next_auto = t + (top == maxtop ? END_HOLD_MS : AUTO_STEP_MS); }
                    else { top = 0; next_auto = t + END_HOLD_MS; }   // znovu od zacatku
                }
        }
    }
}

// ------------------------------------------------------------
void _init(void)
{
    printf("[START] RSS ctecka (menu zdroju, ROT270)\n"); FL();

    // stejne jako HODINy: jadro drzi MISTNI cas (jako firmware PAX) -> bez prepoctu
    setenv("TZ", "UTC0", 1);
    tzset();

    if (fb_init() != 0) return;

    // automaticky test HTTPS (hodiny autorun.flag + rsstest.flag): vsechny feedy primo, log, konec
    if (access("/data/app/MAINAPP/rsstest.flag", F_OK) == 0) {
        unlink("/data/app/MAINAPP/rsstest.flag");
        FILE *lg = fopen("/tmp/rsstest.log", "w");
        int ok = 0, n = 0;
        long tw = now_ms();
        for (int w = 0; now_ms() - tw < 120000; w++) {   // po bootu: Wi-Fi + DNS, max 2 min skutecneho casu
            char m[32]; snprintf(m, sizeof m, "cekam na sit %ld s", (now_ms() - tw) / 1000);
            show_message("HTTPS test", m, COLOR_WHITE);
            int route = 0; FILE *rf = fopen("/proc/net/route", "r");
            if (rf) { char l[160]; while (fgets(l, sizeof l, rf)) if (strstr(l, "\t00000000\t")) route = 1; fclose(rf); }
            if (!route) { if (lg && w % 10 == 0) { fprintf(lg, "net wait %ld s: no default route (Wi-Fi off?)\n", (now_ms() - tw) / 1000); fflush(lg); } sleep(1); continue; }
            char e2[64];
            if (web_get("http://www.bbc.co.uk/", "/tmp/rsstest.net", e2, sizeof e2) == 0 || !strncmp(e2, "HTTP", 4)) break;
            if (lg) { fprintf(lg, "net wait %ld s: %s\n", (now_ms() - tw) / 1000, e2); fflush(lg); }
            sleep(1);
        }
        for (int i = 0; i < NFEEDS; i++) {
            if (!FEEDS[i].url || !strcmp(FEEDS[i].url, FEED_HELP)) continue;
            char m[48]; snprintf(m, sizeof m, "%d: %s", n + 1, FEEDS[i].name);
            show_message("HTTPS test", m, COLOR_WHITE);
            char err[64] = ""; long t0 = now_ms();
            int r = web_get(FEEDS[i].url, RSS_FILE, err, sizeof err);
            long ms = now_ms() - t0;
            int items = 0;
            if (r == 0) { parse_rss_titles(RSS_FILE); items = g_item_count; }
            n++; if (r == 0 && items > 0) ok++;
            if (lg) { fprintf(lg, "%-20s %s %5ld ms items=%2d %s\n", FEEDS[i].name, r == 0 ? "OK  " : "FAIL", ms, items, err); fflush(lg); }
        }
        if (lg) { fprintf(lg, "RSSTEST: %d/%d OK\n", ok, n); fclose(lg); }
        return;
    }
    input_open_all();

    int sel = 2;                                    // Spectristi
    for (;;) {
        int r = source_menu(sel);
        if (r < 0) break;
        sel = r;

        if (!strcmp(FEEDS[sel].url, FEED_HELP)) {
            load_help();
            if (start_scrolling() == IN_EXIT) break;
            continue;
        }

        char msg[48];
        snprintf(msg, sizeof(msg), "%s", FEEDS[sel].name);
        // primo pres HTTPS (bez zateze proxy); proxy jen jako zaloha
        show_message("Stahuji RSS (https)...", msg, COLOR_WHITE);
        char err[64];
        long t0 = now_ms();
        if (web_get(FEEDS[sel].url, RSS_FILE, err, sizeof err) != 0) {
            printf("[HTTPS] %s: %s -> proxy\n", FEEDS[sel].url, err); FL();
            char m2[64]; snprintf(m2, sizeof m2, "https: %s, zkousim proxy", err);
            show_message("Stahuji RSS pres proxy...", m2, COLOR_YELLOW);
            if (download_rss_via_proxy(FEEDS[sel].url, RSS_FILE) != 0) {
                show_message("CHYBA stahovani (https i proxy)!", msg, COLOR_RED);
                sleep(3);
                continue;
            }
        } else { printf("[HTTPS] OK za %ld ms\n", now_ms() - t0); FL(); }
        show_message("RSS OK - parsuje se...", msg, COLOR_GREEN);
        parse_rss_titles(RSS_FILE);
        if (g_item_count == 0) {
            show_message("CHYBA: zadne RSS polozky.", msg, COLOR_RED);
            sleep(3);
            continue;
        }
        if (start_scrolling() == IN_EXIT) break;
    }

    input_close_all();
    printf("[OK] Ukoncuji program.\n"); FL();
}

int main() {
    _init();
    if (fb_ptr) munmap(fb_ptr, finfo.line_length * vinfo.yres);
    if (fbfd >= 0) close(fbfd);
    return 0;
}
