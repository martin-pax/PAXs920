// rssCesky.c – RSS načítané přes proxy + česky + SKROLOVÁNÍ A VŠE ROTACE 270°

#define FB_DEV "/dev/fb"
#define PROXY_IP "90.181.7.141"
#define PROXY_PORT 64080
#define RSS_URL "https://api-web.novinky.cz/v1/timelines/62baab43a1bac57b7436dc07?xml=rss"
#define MAX_ITEMS 50 
#define MAX_LEN 512 

#include <stdio.h>
#include <sys/mman.h>
#include <iconv.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <linux/input.h> 
#include <poll.h>
#include <sys/time.h> // TOTO JE KLÍČOVÝ ŘÁDEK pro definici pollfd a POLLIN

// ------------------------------------------------------------
// NAČTI fontCZ.h
// ------------------------------------------------------------
#include "fontCZ.h" 

// ------------------------------------------------------------
// Barevné konstanty a Velikost Písma 
// POZOR: Používáme FONT_HEIGHT a FONT_WIDTH definované v fontCZ.h!
// ------------------------------------------------------------
#define FONT_SIZE 1
#define LINE_WIDTH (FONT_HEIGHT * FONT_SIZE + 1) // Používáme šířku pro posun

#define COLOR_YELLOW 0xFFE0
#define COLOR_WHITE 0xFFFF
#define COLOR_RED 0xF800
#define COLOR_GREEN 0x07E0

// ------------------------------------------------------------
// Struktura pro uložení RSS položky
// ------------------------------------------------------------
typedef struct {
    char title[MAX_LEN];
    char description[MAX_LEN];
} rss_item_t;

// Globální pole pro položky a jejich počet
rss_item_t g_items[MAX_ITEMS];
int g_item_count = 0;

// ------------------------------------------------------------
// Framebuffer pointer
// ------------------------------------------------------------
static int fbfd = -1;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static unsigned short *fb_ptr = NULL;

// ------------------------------------------------------------
static inline void FL(void){ fflush(stdout); }
// ------------------------------------------------------------

// ------------------------------------------------------------
// Inicializace framebufferu
// ------------------------------------------------------------
int fb_init(void) {
    fbfd = open(FB_DEV, O_RDWR);
    if (fbfd < 0) { perror("open fb"); return -1; }
    if (ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        perror("FBIOGET_FSCREENINFO"); return -1;
    }
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        perror("FBIOGET_VSCREENINFO"); return -1;
    }
    size_t fb_size = finfo.line_length * vinfo.yres;
    fb_ptr = mmap(0, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fb_ptr == MAP_FAILED) { perror("mmap"); return -1; }
    printf("[INFO] FB %ux%u %u bpp\n", vinfo.xres, vinfo.yres, vinfo.bits_per_pixel); FL();
    return 0;
}

// ------------------------------------------------------------
// Vymaz displej
// ------------------------------------------------------------
void fb_clear(unsigned short color) {
    for (int y = 0; y < vinfo.yres; y++) {
        for (int x = 0; x < vinfo.xres; x++) {
            fb_ptr[y * (finfo.line_length/2) + x] = color;
        }
    }
}

// ------------------------------------------------------------
// Stáhni RSS přes HTTP-proxy
// ------------------------------------------------------------
int download_rss_via_proxy(const char *rss_url, const char *outfile)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); return -1; }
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
    int header = 1;
    int hdr_pos = 0;
    const char *delim = "\r\n\r\n";

    while (1) {
        ssize_t r = recv(s, buf, sizeof(buf), 0);
        if (r <= 0) break;

        int start = 0;
        if (header) {
            for (int i = 0; i < r; i++) {
                if (buf[i] == delim[hdr_pos]) {
                    hdr_pos++;
                    if (hdr_pos == 4) {
                        header = 0;
                        start = i + 1;
                        break;
                    }
                } else {
                    hdr_pos = (buf[i] == '\r') ? 1 : 0;
                }
            }
            if (header) continue;
        }
        fwrite(buf + start, 1, r - start, f);
    }
    fclose(f);
    close(s);
    return 0;
}

// ------------------------------------------------------------
// Převod UTF-8 -> ISO-8859-2
// ------------------------------------------------------------
// HTML entity (&amp; &quot; &#8230; ...) a typograficke znaky -> ASCII,
// zbytek UTF-8 se nechava pro iconv
static void utf8_cleanup(const char *in, char *out, size_t out_size)
{
    static const struct { const char *from, *to; } R[] = {
        {"&amp;","&"}, {"&quot;","\""}, {"&apos;","'"}, {"&#39;","'"}, {"&lt;","<"}, {"&gt;",">"},
        {"&nbsp;"," "}, {"&#8230;","..."}, {"&#8211;","-"}, {"&#8212;","-"},
        {"\xE2\x80\xA6","..."},                           // …
        {"\xE2\x80\x9C","\""}, {"\xE2\x80\x9D","\""}, {"\xE2\x80\x9E","\""},   // “ ” „
        {"\xE2\x80\x98","'"}, {"\xE2\x80\x99","'"}, {"\xE2\x80\x9A","'"},      // ‘ ’ ‚
        {"\xE2\x80\x93","-"}, {"\xE2\x80\x94","-"},       // – —
        {"\xC2\xA0"," "}, {"\xE2\x80\xAF"," "},           // nedelitelne mezery
        {"\xC2\xAB","\""}, {"\xC2\xBB","\""},             // « »
        {"<![CDATA[",""}, {"]]>",""},
    };
    size_t o = 0;
    while (*in && o + 4 < out_size) {
        int hit = 0;
        for (unsigned k = 0; k < sizeof(R)/sizeof(R[0]); k++) {
            size_t n = strlen(R[k].from);
            if (!strncmp(in, R[k].from, n)) {
                for (const char *t = R[k].to; *t && o + 1 < out_size; t++) out[o++] = *t;
                in += n; hit = 1; break;
            }
        }
        if (hit) continue;
        if (*in == '\n' || *in == '\r' || *in == '\t') { out[o++] = ' '; in++; continue; }
        out[o++] = *in++;
    }
    out[o] = 0;
}

// Prevod UTF-8 -> ISO-8859-2. Nepreveditelny znak se preskoci (driv iconv
// na prvnim takovem znaku skoncil a zbytek textu se ztratil).
void utf8_to_iso8859_2(const char *in, char *out, size_t out_size)
{
    char clean[MAX_LEN * 4];
    utf8_cleanup(in, clean, sizeof(clean));

    char *input_ptr = clean;
    size_t input_size = strlen(clean);
    char *output_ptr = out;
    size_t output_left = out_size - 1;

    iconv_t conv = iconv_open("ISO-8859-2", "UTF-8");
    if (conv == (iconv_t)-1) { perror("iconv_open"); snprintf(out, out_size, "%s", clean); return; }

    while (input_size > 0 && output_left > 0) {
        if (iconv(conv, &input_ptr, &input_size, &output_ptr, &output_left) != (size_t)-1) break;
        if (errno == EILSEQ || errno == EINVAL) {
            // preskocit cely UTF-8 znak a dat misto nej '?'
            unsigned char c = (unsigned char)*input_ptr;
            size_t skip = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
            if (skip > input_size) skip = input_size;
            input_ptr += skip; input_size -= skip;
            *output_ptr++ = '?'; output_left--;
        } else break;                                  // E2BIG - plny vystup
    }
    *output_ptr = 0;
    iconv_close(conv);
}
// ------------------------------------------------------------
// Funkce pro čekání s přerušením stiskem klávesy (POLL)
// ------------------------------------------------------------
// ------------------------------------------------------------
// ------------------------------------------------------------
// ZJISTÍ, zda byla stisknuta jakákoliv klávesa (neblokující)
// KONTROLUJE POUZE event0
// ------------------------------------------------------------
int check_for_any_button()
{
    const char *EV_PATH = "/dev/input/event0";
    struct input_event ev;
    int exit_requested = 0;
    
    // Otevřeme event0 v NEBLOKUJÍCÍM režimu
    int fd = open(EV_PATH, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return 0; // Pokud se nepodaří otevřít, není co kontrolovat
    
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    
    // Nečekáme, jen ověříme okamžitě (timeout = 0)
    int ret = poll(&pfd, 1, 0);

    if (ret > 0 && (pfd.revents & POLLIN)) {
        // Čteme všechny dostupné eventy
        while(read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
            // Typ klávesy a stisk (value==1) - jakákoliv klávesa kromě 0
            if(ev.type == EV_KEY && ev.value == 1 && ev.code != 0) {
                printf("[INFO] Zaznamenán stisk klávesy na (event0, code: %d). Ukončuji.\n", ev.code); FL();
                exit_requested = 1;
                break;
            }
        }
    }
    
    close(fd);
    return exit_requested;
}

// ------------------------------------------------------------
// Funkce pro čekání s přerušením stiskem klávesy (POLL)
// KONTROLUJE POUZE event0
// ------------------------------------------------------------
int poll_wait_for_key(int timeout_ms)
{
    const char *EV_PATH = "/dev/input/event0";
    
    // 1. Otevřeme event0 v blokujícím režimu
    int fd = open(EV_PATH, O_RDONLY);
    if (fd < 0) {
        // Pokud se nepodaří otevřít, použijeme sleep jako zálohu
        usleep(timeout_ms * 1000);
        return 0;
    }

    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;

    // 2. Čekáme na vstup (poll)
    int ret = poll(&pfd, 1, timeout_ms);
    int key_pressed = 0;
    
    if (ret > 0 && (pfd.revents & POLLIN)) {
        struct input_event ev;
        // Bylo čteno, spotřebujeme event
        while(read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
            if(ev.type == EV_KEY && ev.value == 1 && ev.code != 0) {
                key_pressed = 1;
                printf("[INFO] Zaznamenán stisk klávesy (event0, code: %d) během čekání. Ukončuji.\n", ev.code); FL();
                // Není potřeba číst dál, klávesa stisknuta
                break; 
            }
        }
    }

    // 3. Uklid
    close(fd);
    
    return key_pressed;
}

// ------------------------------------------------------------
// Parsování RSS – plní globální strukturu
// ------------------------------------------------------------
void parse_rss_titles(const char *file)
{
    FILE *f = fopen(file, "r");
    if (!f) { perror("fopen RSS"); return; }

    char line[4096];
    char temp_title_utf8[MAX_LEN * 4] = {0};
    char temp_desc_utf8[MAX_LEN * 4] = {0};
    g_item_count = 0;
    int current_item_index = -1;

    while (fgets(line, sizeof(line), f)) {
        char *t = strstr(line, "<title>");
        char *te = strstr(line, "</title>");
        char *d = strstr(line, "<description>");
        char *de = strstr(line, "</description>");
        
        if (t && te) {
            t += 7; *te = 0;
            current_item_index++;
            
            if (current_item_index > 0 && g_item_count < MAX_ITEMS) {
                strncpy(temp_title_utf8, t, sizeof(temp_title_utf8) - 1);
            }
        }
        
        if (d && de) {
            d += 13; *de = 0;
            
            if (current_item_index > 0 && g_item_count < MAX_ITEMS) {
                strncpy(temp_desc_utf8, d, sizeof(temp_desc_utf8) - 1);
                
                utf8_to_iso8859_2(temp_title_utf8, g_items[g_item_count].title, MAX_LEN);
                utf8_to_iso8859_2(temp_desc_utf8, g_items[g_item_count].description, MAX_LEN);
                g_item_count++;
            }
        }
    }
    
    fclose(f);
    printf("[INFO] Naparsováno a uloženo položek: %d\n", g_item_count); FL();
}

// ------------------------------------------------------------
// ZJISTÍ, zda byla stisknuta klávesa 'q'
// ------------------------------------------------------------
int check_for_exit_button()
{
    const char *evs[] = {"/dev/input/event0","/dev/input/event1","/dev/input/event2","/dev/input/event3"};
    int fds[4];
    struct input_event ev;
    int exit_requested = 0;

    for(int i=0;i<4;i++) fds[i]=open(evs[i],O_RDONLY|O_NONBLOCK);

    for(int i=0;i<4;i++)
    {
        if(fds[i]<0) continue;
        
        while(read(fds[i], &ev, sizeof(ev)) == sizeof(ev))
        {
            if(ev.type==EV_KEY && ev.value==1 && ev.code == KEY_Q)
            {
                printf("[INFO] Klávesa 'q' stisknuta. Ukončuji.\n"); FL();
                exit_requested = 1;
                break;
            }
        }
        close(fds[i]);
    }
    
    return exit_requested;
}

// ------------------------------------------------------------
// FUNKCE PRO POSUN OBSAHU DISPLEJE NAHORU (v X-směru na rotovaném 270° displeji)
// ------------------------------------------------------------
void scroll_content_up(int shift_x) {
/**
 * Posune celý obsah framebufferu doprava o zadaný počet pixelů (shift_x).
 * Nově odkrytý levý okraj se vyplní černou barvou (0x0000).
 * Pracuje s 16-bitovým RGB 565 formátem.
 */

    if (fbfd < 0 || !fb_ptr || shift_x <= 0) return;

    // Sirka jednoho pixelu: 2 bajty (RGB 565)
    const size_t pixel_bytes = 2; 
    
    // Delka jednoho radku v bajtech (finfo.line_length)
    size_t line_length = finfo.line_length; 
    
    // Celkova velikost pameti FB v bajtech
    size_t total_fb_size = (size_t)vinfo.yres * line_length;
    
    // Pocet bajtu, o kolik se posunujeme
    size_t shift_bytes = (size_t)shift_x * pixel_bytes;

    // Kolik bajtu se efektivne kopiruje
    size_t copy_bytes = total_fb_size - shift_bytes;

    unsigned char *ptr_byte = (unsigned char *)fb_ptr;

    // 1. Posun dat doprava (Memmove)
    // ZDROJ: Zacatek FB (ptr_byte)
    unsigned char *src = ptr_byte; 
    // CIL: Posunuty o shift_bytes doprava
    unsigned char *dest = ptr_byte + shift_bytes; 

    // memmove bezpecne presune data, protoze CIL je vetsi nez ZDROJ.
    memmove(dest, src, copy_bytes);

    // 2. Vymazání nově odkrytého levého okraje - MUSÍ BÝT VE SMYČCE
    
    // Vymazáváme 'shift_bytes' na začátku každého řádku.
    unsigned char *current_line_ptr = ptr_byte;
   
    for (int ly = 0; ly < vinfo.yres; ly++) {
        // Vymažeme 'shift_bytes' (nově odkrytý okraj) na začátku aktuálního řádku.
        memset(current_line_ptr, 0x00, shift_bytes);
        
        // Přesun na začátek dalšího řádku (o line_length bajtů)
        current_line_ptr += line_length;
    }
 }

// ------------------------------------------------------------
// Rolovani: vsechny zpravy se zalomi na radky (po slovech), zobrazuje se okno
// radku. Kresli se do zalozniho bufferu a cely snimek se kopiruje do FB, takze
// nic nevyjede mimo displej. Ovladani:
//   2 / sipka nahoru   = o radek nahoru      8 / sipka dolu = o radek dolu
//   4 / PgUp           = o stranku nahoru    6 / PgDn       = o stranku dolu
//   5 / ENTER(zel.)    = pauza / pokracovat (auto-rolovani)
//   X (cervena) / 0 / Q / ESC = konec
// Po konci seznamu se po chvili zacne znovu od zacatku (neukonci se).
// ------------------------------------------------------------
#define SCR_W 240                      // logicka sirka (na vysku)
#define SCR_H 320                      // logicka vyska
#define ROW_H 9                        // vyska radku v px (font 7 + mezera)
#define COL_W (FONT_WIDTH + 1)         // 6 px na znak
#define MARGIN_X 3
#define TXT_COLS ((SCR_W - 2 * MARGIN_X) / COL_W)   // 39 znaku
#define TOP_Y 4
#define STATUS_H 12
#define VIS_ROWS ((SCR_H - TOP_Y - STATUS_H) / ROW_H)
#define MAX_ROWS 1200

#define PAD_SC_2 3
#define PAD_SC_4 5
#define PAD_SC_5 6
#define PAD_SC_6 7
#define PAD_SC_8 9
#define PAD_SC_0 11
#define PAD_SC_ENTER 28
#define PAD_SC_ESC 223

#define AUTO_STEP_MS 700               // auto-rolovani: 1 radek za 0.7 s
#define MANUAL_HOLD_MS 8000            // po rucnim rolovani pauza auto-rolovani
#define END_HOLD_MS 4000               // na konci seznamu chvili pockat

typedef struct { char txt[TXT_COLS + 1]; unsigned short color; } row_t;
static row_t g_rows[MAX_ROWS];
static int g_nrows = 0;
static unsigned short g_back[SCREEN_WIDTH * SCREEN_HEIGHT];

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

// logicky pixel (x 0..239 zleva, y 0..319 shora) -> zalozni buffer (stejne jako draw_pixel_rot270)
static inline void back_pixel(int x, int y, unsigned short c) {
    if (x < 0 || x >= SCR_W || y < 0 || y >= SCR_H) return;
    g_back[x * SCREEN_WIDTH + (SCREEN_WIDTH - 1 - y)] = c;
}

static void back_text(const char *t, int x, int y, unsigned short color) {
    for (; *t; t++, x += COL_W) {
        const unsigned char *glyph = font + ((unsigned char)*t * FONT_WIDTH);
        for (int i = 0; i < FONT_WIDTH; i++)
            for (int j = 0; j < FONT_HEIGHT; j++)
                if (glyph[i] & (1 << j)) back_pixel(x + i, y + j, color);
    }
}

static void render_view(int top, int paused) {
    memset(g_back, 0, sizeof(g_back));
    for (int r = 0; r < VIS_ROWS && top + r < g_nrows; r++)
        back_text(g_rows[top + r].txt, MARGIN_X, TOP_Y + r * ROW_H, g_rows[top + r].color);

    // stavovy radek dole
    int sy = SCR_H - STATUS_H;
    for (int x = 0; x < SCR_W; x++) back_pixel(x, sy, 0x39E7);
    char st[48];
    int maxtop = g_nrows > VIS_ROWS ? g_nrows - VIS_ROWS : 0;
    int pct = maxtop ? top * 100 / maxtop : 100;
    snprintf(st, sizeof(st), "%s 2/8 rolovat  X konec  %3d%%", paused ? "PAUZA" : "     ", pct);
    back_text(st, MARGIN_X, sy + 3, paused ? COLOR_RED : COLOR_GREEN);

    memcpy(fb_ptr, g_back, sizeof(g_back));
}

static long now_ms(void) {
    struct timeval tv; gettimeofday(&tv, NULL);      // clock_gettime je na stare glibc v librt
    return tv.tv_sec * 1000L + tv.tv_usec / 1000;
}

enum { IN_NONE, IN_UP, IN_DOWN, IN_PGUP, IN_PGDN, IN_PAUSE, IN_EXIT };

// prevod klavesy z keypadu (vlastni scancody) i z USB klavesnice (linux KEY_*)
static int map_key(int code) {
    switch (code) {
        case PAD_SC_2: case KEY_UP:       return IN_UP;
        case PAD_SC_8: case KEY_DOWN:     return IN_DOWN;
        case PAD_SC_4: case KEY_PAGEUP:   return IN_PGUP;
        case PAD_SC_6: case KEY_PAGEDOWN: return IN_PGDN;
        case PAD_SC_5: case PAD_SC_ENTER: case KEY_SPACE: case KEY_KPENTER: return IN_PAUSE;
        case PAD_SC_ESC: case PAD_SC_0: case KEY_Q: case KEY_ESC: case KEY_BACKSPACE: return IN_EXIT;
    }
    return IN_NONE;
}

#define MAX_IN 8
static int g_infd[MAX_IN], g_nin = 0;

static void input_open_all(void) {
    int k = open("/dev/keypad", O_RDONLY | O_NONBLOCK);
    if (k >= 0) g_infd[g_nin++] = k;
    for (int n = 0; n < 8 && g_nin < MAX_IN; n++) {
        char p[32]; snprintf(p, sizeof(p), "/dev/input/event%d", n);
        int fd = open(p, O_RDONLY | O_NONBLOCK);
        if (fd >= 0) g_infd[g_nin++] = fd;
    }
    printf("[INFO] vstupnich zarizeni: %d\n", g_nin); FL();
}
static void input_close_all(void) {
    for (int i = 0; i < g_nin; i++) close(g_infd[i]);
    g_nin = 0;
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
            if (m == IN_PAUSE && ev.value == 2) continue;
            if (m != IN_NONE && res == IN_NONE) {
                res = m;
                printf("[KEY] code %d -> %d\n", ev.code, m); FL();
            }
        }
    }
    return res;
}

void start_scrolling(void)
{
    build_rows();
    printf("[INFO] radku: %d, viditelnych: %d\n", g_nrows, VIS_ROWS); FL();
    input_open_all();

    int maxtop = g_nrows > VIS_ROWS ? g_nrows - VIS_ROWS : 0;
    int top = 0, paused = 0;
    long next_auto = now_ms() + END_HOLD_MS;      // nejdriv chvili nechat prvni stranku

    for (;;) {
        render_view(top, paused);
        long t = now_ms();
        int wait = paused ? 500 : (int)(next_auto - t);
        if (wait < 0) wait = 0;
        if (wait > 500) wait = 500;               // aby se stav prekresloval
        int in = input_wait(wait);
        t = now_ms();

        switch (in) {
            case IN_EXIT: input_close_all(); return;
            case IN_UP:   if (top > 0) top--;                  next_auto = t + MANUAL_HOLD_MS; break;
            case IN_DOWN: if (top < maxtop) top++;             next_auto = t + MANUAL_HOLD_MS; break;
            case IN_PGUP: top -= VIS_ROWS - 1; if (top < 0) top = 0;          next_auto = t + MANUAL_HOLD_MS; break;
            case IN_PGDN: top += VIS_ROWS - 1; if (top > maxtop) top = maxtop; next_auto = t + MANUAL_HOLD_MS; break;
            case IN_PAUSE: paused = !paused; next_auto = t + AUTO_STEP_MS; break;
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
    printf("==================================\n"); FL();
    printf("[START] RSS přes PROXY a SKROLOVÁNÍ (ROT270)\n"); FL();
    printf("==================================\n"); FL();

    if (fb_init() != 0) return;
    fb_clear(0x0000);

    // Stahování - POUŽITO draw_text_rot270
    draw_text_rot270(fb_ptr, "Stahuji RSS pres proxy...", vinfo.xres - LINE_WIDTH, 10, COLOR_YELLOW, FONT_SIZE);
    int ok = download_rss_via_proxy(RSS_URL, "/tmp/rss.xml");

    if (ok != 0) {
        draw_text_rot270(fb_ptr, "CHYBA proxy nebo stahovani!", vinfo.xres - (2 * LINE_WIDTH), 10, COLOR_RED, FONT_SIZE);
        sleep(5);
        return;
    }

    // Parsing - POUŽITO draw_text_rot270
    draw_text_rot270(fb_ptr, "RSS OK – parsuje se...", vinfo.xres - (2 * LINE_WIDTH), 10, COLOR_GREEN, FONT_SIZE);
    parse_rss_titles("/tmp/rss.xml");
    
    // Spuštění skrolování
    if (g_item_count > 0) {
        printf("[INFO] Spouštím skrolování...\n"); FL();
        start_scrolling();
    } else {
        draw_text_rot270(fb_ptr, "CHYBA: Nenalezeny zadne RSS polozky.", vinfo.xres - (3 * LINE_WIDTH), 10, COLOR_RED, FONT_SIZE);
        sleep(5);
    }
    
    printf("[OK] Ukončuji program.\n"); FL();
}

int main() {
    _init();
    
    // Uklid
    if (fbfd >= 0) {
        munmap(fb_ptr, finfo.line_length * vinfo.yres);
        close(fbfd);
    }
    
    return 0;
}
