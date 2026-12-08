// rssCesky.c – RSS ctecka v2: prime HTTPS (proxy jen zaloha), fonty DejaVu s diakritikou,
// plynule rolovani, dotyk, nastaveni, Matrix screensaver. Displej na vysku (ROT270).
//
// Ovladani:
//   menu zdroju : 2/8 vyber, 1/7 (4/6) o stranku, 5/ENTER otevrit, 0/X konec; dotyk: tuk = otevrit, tah = posun
//   cteni       : 2/8 radek, 1/7 (4/6) stranka, 3/9 mensi/vetsi pismo, 5 pauza, 0 menu, X konec
//                 dotyk: tah = rolovani, tuk = pauza, svih doleva/doprava = pismo
// Zobrazeni a ovladani: rss_ui.inc, fonty: rssfonts.h (gen_rssfonts.py), HTTPS: https_get.c
// Build: prelozit.sh

#define FB_DEV "/dev/fb"
#define PROXY_IP "90.181.7.141"
#define PROXY_PORT 64080
#define RSS_FILE "/tmp/rss.xml"
#define MAX_ITEMS 60
#define MAX_LEN 512
#define MAX_XML (512 * 1024)

#define _GNU_SOURCE
#include <stdio.h>
#include <ctype.h>
#include <strings.h>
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

#define SCREEN_WIDTH 320          // framebuffer PAXu (na sirku)
#define SCREEN_HEIGHT 240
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
#define FEED_SETTINGS "settings"
static const feed_t FEEDS[] = {
    { "Help - how to use (English)", FEED_HELP },
    { "Nastaveni / Settings", FEED_SETTINGS },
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
    char link[400];                 // odkaz na cely clanek (<link>)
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
#ifdef RSS_HOSTTEST
    static unsigned short hostfb[320 * 240]; fb_ptr = hostfb; return 0;
#endif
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
        // pismena s diakritikou (HTML nazvy) - stranky je casto pisou jako entity
        {"aacute",0xE1},{"Aacute",0xC1},{"eacute",0xE9},{"Eacute",0xC9},{"iacute",0xED},{"Iacute",0xCD},
        {"oacute",0xF3},{"Oacute",0xD3},{"uacute",0xFA},{"Uacute",0xDA},{"yacute",0xFD},{"Yacute",0xDD},
        {"ccaron",0x10D},{"Ccaron",0x10C},{"dcaron",0x10F},{"Dcaron",0x10E},{"ecaron",0x11B},{"Ecaron",0x11A},
        {"ncaron",0x148},{"Ncaron",0x147},{"rcaron",0x159},{"Rcaron",0x158},{"scaron",0x161},{"Scaron",0x160},
        {"tcaron",0x165},{"Tcaron",0x164},{"zcaron",0x17E},{"Zcaron",0x17D},{"uring",0x16F},{"Uring",0x16E},
        {"auml",0xE4},{"Auml",0xC4},{"ouml",0xF6},{"Ouml",0xD6},{"uuml",0xFC},{"Uuml",0xDC},{"szlig",0xDF},
        {"lacute",0x13A},{"racute",0x155},{"ocirc",0xF4},{"lcaron",0x13E},{"Lcaron",0x13D},
        {"aogon",0x105},{"eogon",0x119},{"lstrok",0x142},{"Lstrok",0x141},{"nacute",0x144},{"sacute",0x15B},
        {"zacute",0x17A},{"zdot",0x17C},{"cacute",0x107},{"Sacute",0x15A},{"Zdot",0x17B},
        {"copy",0xA9},{"deg",0xB0},{"times",0xD7},{"middot",'.'},{"bull",'-'},{"euro",0x20AC},{"shy",0},
        {"thinsp",' '},{"ensp",' '},{"emsp",' '},{"zwj",0},{"zwnj",0},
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
                if (ok) { if (cp) o += put_utf8(out + o, cp); in = semi + 1; continue; }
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
        {   // <link>URL</link> (RSS 2.0); CDATA a mezery pryc
            char lk[800]; g_items[g_item_count].link[0] = 0;
            if (tag_text(it, end, "link", lk, sizeof(lk)) || tag_text(it, end, "guid", lk, sizeof(lk))) {
                char *a = lk; if (!strncmp(a, "<![CDATA[", 9)) a += 9;
                while (*a == ' ' || *a == '\n' || *a == '\r' || *a == '\t') a++;
                char *e = strstr(a, "]]>"); if (e) *e = 0;
                int n = strlen(a); while (n > 0 && (a[n-1] == ' ' || a[n-1] == '\n' || a[n-1] == '\r' || a[n-1] == '\t')) a[--n] = 0;
                // &amp; v URL
                char *q; while ((q = strstr(a, "&amp;"))) memmove(q + 1, q + 5, strlen(q + 5) + 1);
                if (!strncmp(a, "http", 4)) snprintf(g_items[g_item_count].link, sizeof g_items[0].link, "%s", a);
            }
        }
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


#include "rss_ui.inc"
