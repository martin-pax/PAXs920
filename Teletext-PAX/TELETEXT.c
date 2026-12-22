// TELETEXT.c - Teletext CT pro PAX S920 (v2): primo pres HTTPS, bez proxy
//
// Zdroj: API CT  https://api-teletext.ceskatelevize.cz
//   /pages                    JSON: seznam stranek, podstranky, klikaci odkazy (souradnice v obrazku)
//   /pages/<NNN[X]>/image.webp  obrazek stranky 312x276, bezztratove WebP -> dekoduje simplewebp.h
// Stahovani: ../textCZ/https_get.c (mbedTLS, vlastni DNS, gzip). Pismo: ../textCZ/rssfonts.h.
//
// Ovladani (displej na sirku 320x240):
//   cislice      3 cislice = prejit na stranku (cislo se ukazuje vlevo nahore)
//   zeleny ENTER dalsi stranka         zluta <   predchozi stranka (pri psani maze cislici)
//   ALPHA        dalsi podstranka      FUNC      zmenseni na celou obrazovku / 1:1 s posunem
//   cervene X    konec
//   dotyk: tuk na cislo stranky v teletextu = prechod, levy okraj = predchozi, pravy = dalsi,
//          stred = dalsi podstranka, svih doleva = predchozi / doprava = dalsi stranka,
//          svih nahoru = dalsi / dolu = predchozi podstranka, tah = posun (rezim 1:1)
//   USB / BT klavesnice: cislice, sipky (stranky / podstranky), Enter, Backspace, Esc
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <poll.h>
#include <sys/time.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <linux/input.h>

#define SIMPLEWEBP_IMPLEMENTATION
#include "simplewebp.h"
#include "../textCZ/rssfonts.h"
#include "../AI/btstack/port/pax-h4/btinput.h"

int web_get(const char *url, const char *outfile, char *err, int errlen);   // ../textCZ/https_get.c

#define API      "https://api-teletext.ceskatelevize.cz"
#define LIST_FILE "/tmp/tt_pages.json"
#define IMG_FILE  "/tmp/tt_page.webp"
#define CFG_FILE  "/data/app/MAINAPP/teletext.cfg"
#define FB_W 320
#define FB_H 240
#define REFRESH_MS   60000          // obnova zobrazene stranky
#define LIST_MS     300000          // obnova seznamu stranek

static inline void FL(void){ fflush(stdout); }
// ms od startu programu: tv_sec * 1000 v 32bit long preteka (znamenko se meni kazdych ~24,8 dne
// -> porovnani s 0 / casovace prestaly fungovat). Od startu zacina na >= 1000 ms.
static long now_ms(void){ static long t0 = 0; struct timeval tv; gettimeofday(&tv, NULL); if (!t0) t0 = (long)tv.tv_sec - 1; return ((long)tv.tv_sec - t0) * 1000L + tv.tv_usec / 1000; }

// ---------------- framebuffer + kresleni ----------------
static uint16_t *g_fb;
static uint16_t g_back[FB_W * FB_H];
static int g_fbfd = -1;
static int fb_open(void){
#ifdef TT_HOSTTEST
    static uint16_t host[FB_W * FB_H]; g_fb = host; return 0;
#endif
    g_fbfd = open("/dev/fb", O_RDWR);
    if (g_fbfd < 0) return -1;
    g_fb = mmap(0, FB_W * FB_H * 2, PROT_READ | PROT_WRITE, MAP_SHARED, g_fbfd, 0);
    if (g_fb == MAP_FAILED){ g_fb = NULL; return -1; }
    return 0;
}
static void flush(void){ if (g_fb) memcpy(g_fb, g_back, sizeof g_back); }
static void fill(int x0, int y0, int w, int h, uint16_t c){
    for (int y = y0; y < y0 + h; y++) if (y >= 0 && y < FB_H) for (int x = x0; x < x0 + w; x++) if (x >= 0 && x < FB_W) g_back[y * FB_W + x] = c;
}
static void blend(int x, int y, uint16_t c, int a){
    if (x < 0 || x >= FB_W || y < 0 || y >= FB_H) return;
    uint16_t *p = &g_back[y * FB_W + x];
    if (a >= 3){ *p = c; return; }
    uint16_t b = *p;
    int r = (((c >> 11) & 31) * a + ((b >> 11) & 31) * (3 - a)) / 3;
    int g = (((c >> 5) & 63) * a + ((b >> 5) & 63) * (3 - a)) / 3;
    int bl = ((c & 31) * a + (b & 31) * (3 - a)) / 3;
    *p = (uint16_t)((r << 11) | (g << 5) | bl);
}
static int text_w(const rf_font_t *f, const char *s){ int w = 0; for (; *s; s++) w += f->g[(unsigned char)*s < 32 ? 0 : (unsigned char)*s - 32].w; return w; }
static int text(const rf_font_t *f, const char *s, int x, int y, uint16_t col){
    for (; *s; s++){
        const rf_glyph_t *g = &f->g[(unsigned char)*s < 32 ? 0 : (unsigned char)*s - 32];
        const uint8_t *b = f->bits + g->off; int n = 0;
        for (int yy = 0; yy < f->h; yy++) for (int xx = 0; xx < g->w; xx++, n++){ int a = (b[n >> 2] >> ((n & 3) * 2)) & 3; if (a) blend(x + xx, y + yy, col, a); }
        x += g->w;
    }
    return x;
}
// stitek s pozadim
static void label(int x, int y, const char *s, uint16_t fg, uint16_t bg){
    const rf_font_t *f = &RF_FONTS[0][1];
    int w = text_w(f, s);
    if (x < 0) x = FB_W + x - w - 6;
    fill(x, y, w + 6, f->h + 2, bg);
    text(f, s, x + 3, y + 1, fg);
}

// ---------------- seznam stranek (JSON /pages) ----------------
static char *g_json; static int g_json_len;
static int g_pages[1000], g_npages;               // existujici cisla stranek, vzestupne
static char g_subs[1000][28];                      // podstranky ("ABC..."), "" = zadne
static int list_load(void){
    char err[64];
    if (web_get(API "/pages", LIST_FILE, err, sizeof err) != 0){ printf("[TT] seznam: %s\n", err); FL(); return -1; }
    FILE *f = fopen(LIST_FILE, "rb"); if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *j = malloc(n + 1); if (!j){ fclose(f); return -1; }
    if (fread(j, 1, n, f) != (size_t)n){ fclose(f); free(j); return -1; }
    fclose(f); j[n] = 0;
    free(g_json); g_json = j; g_json_len = n;
    int present[1000] = {0};
    memset(g_subs, 0, sizeof g_subs);
    for (char *p = j; (p = strstr(p, "\"subpages\"")); p += 10){
        char *q = p - 1;                            // zpet ke klici "NNN"
        while (q > j && *q != '"') q--;             // konec klice
        if (q <= j + 4) continue;
        char *k = q - 1; while (k > j && *k != '"') k--;
        int num = atoi(k + 1);
        if (q - k - 1 != 3 || num < 100 || num > 999) continue;
        present[num] = 1;
        char *a = strchr(p, '['), *ae = a ? strchr(a, ']') : NULL;
        int ns = 0;
        for (char *s = a; s && s < ae && ns < 27; s++) if (*s == '"' && s[1] && s[2] == '"'){ g_subs[num][ns++] = s[1]; s += 2; }
    }
    g_npages = 0;
    for (int i = 100; i < 1000; i++) if (present[i]) g_pages[g_npages++] = i;
    printf("[TT] seznam: %d stranek\n", g_npages); FL();
    return g_npages ? 0 : -1;
}
static int page_exists(int p){ for (int i = 0; i < g_npages; i++) if (g_pages[i] == p) return 1; return g_npages == 0; }
static int page_step(int p, int dir){
    if (!g_npages) return p + dir < 100 ? 999 : p + dir > 999 ? 100 : p + dir;
    int i = 0; while (i < g_npages && g_pages[i] < p) i++;
    if (dir > 0){ if (i < g_npages && g_pages[i] == p) i++; return g_pages[i < g_npages ? i : 0]; }
    i--; return g_pages[i >= 0 ? i : g_npages - 1];
}
// klikaci odkazy aktualni (pod)stranky: [x1,y1,x2,y2] v obrazku -> stranka
typedef struct { int x1, y1, x2, y2, page; } tlink_t;
static tlink_t g_links[64]; static int g_nlinks;
static void links_load(int page, char sub){
    g_nlinks = 0;
    if (!g_json) return;
    char key[16]; snprintf(key, sizeof key, "\"%d%s\"", page, sub ? (char[]){ sub, 0 } : "");
    for (char *p = g_json; (p = strstr(p, key)); p += strlen(key)){
        char *q = p + strlen(key); while (*q == ' ' || *q == ':') q++;
        if (*q != '[') continue;                    // klic v "links", ne v seznamu stranek
        char *e = strchr(q, ']');
        // seznam objektu: hledat "coordinates": [a, b, c, d], "link": N az po uzaviraci ]
        int depth = 0; e = q;
        for (; *e; e++){ if (*e == '[') depth++; else if (*e == ']'){ if (--depth == 0) break; } }
        for (char *c = q; c < e && g_nlinks < 64; ){
            char *co = strstr(c, "\"coordinates\""); if (!co || co > e) break;
            tlink_t L;
            if (sscanf(strchr(co, '[') + 1, "%d , %d , %d , %d", &L.x1, &L.y1, &L.x2, &L.y2) == 4){
                char *lk = strstr(co, "\"link\"");
                if (lk && lk < e){ L.page = atoi(strchr(lk, ':') + 1); if (L.page >= 100 && L.page <= 999) g_links[g_nlinks++] = L; }
            }
            c = co + 13;
        }
        break;
    }
}

// ---------------- obrazek stranky ----------------
static uint16_t *g_img; static int g_iw, g_ih;      // RGB565
static int page_load(int page, char sub, char *err, int errlen){
    char url[160]; static unsigned long ts = 0;
    if (!ts) ts = (unsigned long)time(NULL);
    snprintf(url, sizeof url, API "/pages/%d%s/image.webp?t=%lu", page, sub ? (char[]){ sub, 0 } : "", ts++);
    if (web_get(url, IMG_FILE, err, errlen) != 0) return -1;
    FILE *f = fopen(IMG_FILE, "rb"); if (!f){ snprintf(err, errlen, "soubor"); return -1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *d = malloc(n); if (!d){ fclose(f); return -1; }
    if (fread(d, 1, n, f) != (size_t)n){ fclose(f); free(d); return -1; }
    fclose(f);
    simplewebp *w;
    if (simplewebp_load_from_memory(d, n, NULL, &w)){ free(d); snprintf(err, errlen, "neni webp"); return -1; }
    size_t W, H; simplewebp_get_dimensions(w, &W, &H);
    unsigned char *rgba = malloc(W * H * 4);
    int e = rgba ? simplewebp_decode(w, rgba, NULL) : 1;
    simplewebp_unload(w); free(d);
    if (e){ free(rgba); snprintf(err, errlen, "webp %d", e); return -1; }
    free(g_img); g_img = malloc(W * H * 2); g_iw = W; g_ih = H;
    for (size_t i = 0; i < W * H; i++){ unsigned char *p = rgba + i * 4; g_img[i] = (uint16_t)(((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3)); }
    free(rgba);
    links_load(page, sub);
    printf("[TT] %d%c %dx%d, odkazu %d\n", page, sub ? sub : ' ', g_iw, g_ih, g_nlinks); FL();
    return 0;
}

// zobrazeni: zoom 0 = cely obrazek zmenseny (prumerovani), 1 = 1:1 s posunem
static int g_zoom = 0, g_scroll = 0;
static int g_offx, g_dw, g_dh;                       // geometrie obrazu na displeji
static void draw_image(void){
    memset(g_back, 0, sizeof g_back);
    if (!g_img) return;
    if (g_zoom){
        g_dw = g_iw < FB_W ? g_iw : FB_W; g_dh = g_ih; g_offx = (FB_W - g_dw) / 2;
        int maxs = g_ih - FB_H; if (g_scroll > maxs) g_scroll = maxs; if (g_scroll < 0) g_scroll = 0;
        for (int y = 0; y < FB_H && y + g_scroll < g_ih; y++) memcpy(&g_back[y * FB_W + g_offx], &g_img[(y + g_scroll) * g_iw], g_dw * 2);
        return;
    }
    g_dh = FB_H; g_dw = g_iw * FB_H / g_ih; if (g_dw > FB_W) g_dw = FB_W; g_offx = (FB_W - g_dw) / 2;
    for (int y = 0; y < g_dh; y++){
        int sy0 = y * g_ih / g_dh, sy1 = (y + 1) * g_ih / g_dh; if (sy1 <= sy0) sy1 = sy0 + 1;
        for (int x = 0; x < g_dw; x++){
            int sx0 = x * g_iw / g_dw, sx1 = (x + 1) * g_iw / g_dw; if (sx1 <= sx0) sx1 = sx0 + 1;
            int r = 0, g = 0, b = 0, n = 0;
            for (int sy = sy0; sy < sy1; sy++) for (int sx = sx0; sx < sx1; sx++){
                uint16_t c = g_img[sy * g_iw + sx]; r += c >> 11; g += (c >> 5) & 63; b += c & 31; n++;
            }
            g_back[y * FB_W + g_offx + x] = (uint16_t)(((r / n) << 11) | ((g / n) << 5) | (b / n));
        }
    }
}
// displej -> souradnice v obrazku
static void scr_to_img(int sx, int sy, int *ix, int *iy){
    if (g_zoom){ *ix = sx - g_offx; *iy = sy + g_scroll; return; }
    *ix = (sx - g_offx) * g_iw / (g_dw ? g_dw : 1); *iy = sy * g_ih / (g_dh ? g_dh : 1);
}

// ---------------- vstupy ----------------
enum { K_NONE, K_DIGIT, K_NEXT, K_PREV, K_BACK, K_SUBN, K_SUBP, K_ZOOM, K_EXIT, K_UP, K_DOWN, K_ENTER,
       T_TAP, T_DRAG, T_SWL, T_SWR, T_SWU, T_SWD };
static int g_digit;
#define MAX_IN 10
static int g_in[MAX_IN], g_nin;
static void input_open(void){
    const char *fixed[] = { "/dev/keypad", "/dev/tp" };
    char seen[2][64] = { "", "" };
    for (int i = 0; i < 2; i++){
        int fd = open(fixed[i], O_RDONLY | O_NONBLOCK); if (fd >= 0) g_in[g_nin++] = fd;
        char t[64]; int n = readlink(fixed[i], t, sizeof t - 1);
        if (n > 0){ t[n] = 0; snprintf(seen[i], 64, "%s%s", t[0] == '/' ? "" : "/dev/", t); }
    }
    for (int n = 0; n < 8 && g_nin < MAX_IN; n++){
        char p[32]; snprintf(p, sizeof p, "/dev/input/event%d", n);
        if (!strcmp(p, seen[0]) || !strcmp(p, seen[1])) continue;
        if (!seen[0][0] && n < 4) continue;
        int fd = open(p, O_RDONLY | O_NONBLOCK); if (fd >= 0) g_in[g_nin++] = fd;
    }
}
static int key_map(int c){
    if (c >= 2 && c <= 11){ g_digit = c == 11 ? 0 : c - 1; return K_DIGIT; }          // keypad i USB (KEY_1..KEY_0)
    if (c >= KEY_KP7 && c <= KEY_KP0){ static const int d[] = { 7, 8, 9, -1, 4, 5, 6, -1, 1, 2, 3, 0 }; int v = d[c - KEY_KP7]; if (v >= 0){ g_digit = v; return K_DIGIT; } }
    switch (c){
        case 28: case KEY_KPENTER: return K_ENTER;          // zeleny ENTER / Enter
        case 14: return K_BACK;                              // zluta < / Backspace
        case 69: return K_SUBN;                              // ALPHA
        case 102: return K_ZOOM;                             // FUNC
        case 223: case KEY_ESC: case KEY_Q: return K_EXIT;  // cervene X
        case KEY_RIGHT: case KEY_PAGEDOWN: return K_NEXT;
        case KEY_LEFT: case KEY_PAGEUP: return K_PREV;
        case KEY_UP: return K_UP;
        case KEY_DOWN: return K_DOWN;
        case KEY_TAB: case KEY_S: return K_SUBN;
        case KEY_Z: return K_ZOOM;
    }
    return K_NONE;
}
// dotyk: surove souradnice = body framebufferu (na sirku, bez otoceni)
static int g_tx, g_ty, g_td, g_tp_, g_tsx, g_tsy, g_tlx, g_tly, g_tmv; static long g_tst;
int g_tap_x, g_tap_y, g_drag;
static int touch_sync(void){
    int r = K_NONE;
    if (g_td && !g_tp_){ g_tsx = g_tlx = g_tx; g_tsy = g_tly = g_ty; g_tst = now_ms(); g_tmv = 0; }
    else if (g_td){
        int dx = g_tx - g_tsx, dy = g_ty - g_tsy;
        if (!g_tmv && (abs(dx) > 10 || abs(dy) > 10)) g_tmv = abs(dy) >= abs(dx) ? 1 : 2;
        if (g_tmv == 1 && g_ty != g_tly){ g_drag += g_ty - g_tly; r = T_DRAG; }
        g_tlx = g_tx; g_tly = g_ty;
    } else if (g_tp_){
        int dx = g_tlx - g_tsx, dy = g_tly - g_tsy;
        if (!g_tmv && now_ms() - g_tst < 700){ g_tap_x = g_tsx; g_tap_y = g_tsy; r = T_TAP; }
        else if (g_tmv == 2 && abs(dx) > 40 && abs(dx) > 2 * abs(dy)) r = dx < 0 ? T_SWL : T_SWR;
        else if (g_tmv == 1 && abs(dy) > 40 && abs(dy) > 2 * abs(dx)) r = dy < 0 ? T_SWU : T_SWD;
    }
    g_tp_ = g_td;
    return r;
}
// Bluetooth klavesnice (pax_hid_host, /tmp/btinput.state)
static btin_reader_t g_bt; static int g_bt_ev;
static void bt_key(int u, int down, void *x){
    (void)x; if (!down || g_bt_ev != K_NONE) return;
    if (u >= 0x1E && u <= 0x27){ g_digit = u == 0x27 ? 0 : u - 0x1D; g_bt_ev = K_DIGIT; return; }
    if (u >= 0x59 && u <= 0x62){ g_digit = u == 0x62 ? 0 : u - 0x58; g_bt_ev = K_DIGIT; return; }
    switch (u){
        case 0x28: case 0x58: g_bt_ev = K_ENTER; break;
        case 0x2A: g_bt_ev = K_BACK; break;
        case 0x29: g_bt_ev = K_EXIT; break;
        case 0x4F: case 0x4E: g_bt_ev = K_NEXT; break;
        case 0x50: case 0x4B: g_bt_ev = K_PREV; break;
        case 0x52: g_bt_ev = K_UP; break;
        case 0x51: g_bt_ev = K_DOWN; break;
        case 0x2B: case 0x16: g_bt_ev = K_SUBN; break;
        case 0x1D: g_bt_ev = K_ZOOM; break;
    }
}
#ifdef TT_HOSTTEST
int ht_input(int timeout_ms);
#endif
static int input_wait(int timeout_ms){
#ifdef TT_HOSTTEST
    return ht_input(timeout_ms);
#endif
    static long bt_try = 0;
    if (!g_bt.s && now_ms() > bt_try){ bt_try = now_ms() + 3000; btin_open(&g_bt); }
    struct pollfd pf[MAX_IN];
    for (int i = 0; i < g_nin; i++){ pf[i].fd = g_in[i]; pf[i].events = POLLIN; pf[i].revents = 0; }
    long until = now_ms() + timeout_ms;
    for (;;){
        if (g_bt.s){ g_bt_ev = K_NONE; btin_poll(&g_bt, bt_key, NULL, NULL); if (g_bt_ev != K_NONE) return g_bt_ev; }
        long left = until - now_ms(); if (left <= 0) return K_NONE;
        int slice = g_bt.s && left > 50 ? 50 : (int)left;
        if (poll(pf, g_nin, slice) <= 0) continue;
        int res = K_NONE;
        for (int i = 0; i < g_nin; i++){
            if (!(pf[i].revents & POLLIN)) continue;
            struct input_event ev;
            while (read(pf[i].fd, &ev, sizeof ev) == sizeof ev){
                int m = K_NONE;
                if (ev.type == EV_ABS){ if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) g_tx = ev.value; if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) g_ty = ev.value; continue; }
                if (ev.type == EV_KEY && ev.code == BTN_TOUCH){ g_td = ev.value ? 1 : 0; continue; }
                if (ev.type == EV_SYN && ev.code == SYN_REPORT) m = touch_sync();
                else if (ev.type == EV_KEY && ev.value == 1) m = key_map(ev.code);
                if (m != K_NONE && (res == K_NONE || res == T_DRAG)) res = m;
            }
            pf[i].revents = 0;
        }
        if (res != K_NONE) return res;
    }
}

// ---------------- hlavni smycka ----------------
#ifndef TT_HOSTTEST
void _init(void)
#else
void tt_main(void)
#endif
{
    printf("[START] Teletext v2 (HTTPS, WebP, dotyk)\n"); FL();
    setenv("TZ", "UTC0", 1); tzset();
    if (fb_open() != 0) return;
    if (access("/data/app/MAINAPP/tttest.flag", F_OK) == 0){         // automaticky test (hodiny autorun.flag)
        unlink("/data/app/MAINAPP/tttest.flag");
        FILE *lg = fopen("/tmp/tttest.log", "w");
        for (int w = 0; w < 120; w++){ FILE *rf = fopen("/proc/net/route", "r"); int ok = 0; if (rf){ char l[160]; while (fgets(l, sizeof l, rf)) if (strstr(l, "\t00000000\t")) ok = 1; fclose(rf); } if (ok) break; sleep(1); }
        long t0 = now_ms(); int r = list_load();
        if (lg) fprintf(lg, "list %s %ld ms pages=%d subs764='%s'\n", r ? "FAIL" : "OK", now_ms() - t0, g_npages, g_subs[764]);
        int tp[3] = { 100, 101, 764 }; char ts[3] = { 0, 0, 'C' };
        for (int i = 0; i < 3; i++){
            char err[64] = ""; t0 = now_ms(); r = page_load(tp[i], ts[i], err, sizeof err);
            if (lg) fprintf(lg, "page %d%c %s %ld ms %dx%d links=%d %s\n", tp[i], ts[i] ? ts[i] : ' ', r ? "FAIL" : "OK", now_ms() - t0, g_iw, g_ih, g_nlinks, err);
            if (i == 1 && !r){ draw_image(); label(4, 4, "101", 0xFFFF, 0x0010); flush(); FILE *sf = fopen("/tmp/tt_snap.raw", "wb"); if (sf){ fwrite(g_back, 2, FB_W * FB_H, sf); fclose(sf); } }
        }
        if (lg){ fprintf(lg, "TTTEST: done\n"); fclose(lg); }
        return;
    }
    input_open();
    int page = 100; char sub = 0;
    FILE *cf = fopen(CFG_FILE, "r"); if (cf){ if (fscanf(cf, "%d %d", &page, &g_zoom) < 1) page = 100; fclose(cf); }
    if (page < 100 || page > 999) page = 100;

    memset(g_back, 0, sizeof g_back);
    label(8, 100, "Teletext \xc8T - na\xe8\xedt\xe1m seznam str\xe1nek...", 0xFFFF, 0x0010);
    flush();
    list_load();
    long list_t = now_ms();
    char typed[4] = ""; int ntyped = 0; long typed_t = 0;
    char msg[64] = ""; long msg_until = 0, shown_until = now_ms() + 3000, page_t = 0;
    int need_load = 1;
    for (;;){
        if (need_load){
            if (!page_exists(page)){ snprintf(msg, sizeof msg, "str\xe1nka %d neexistuje", page); msg_until = now_ms() + 2500; page = page_step(page, 1); }
            if (sub && !strchr(g_subs[page], sub)) sub = 0;
            if (!sub && g_subs[page][0]) sub = g_subs[page][0];
            char err[64];
            label(4, 4, "na\xe8\xedt\xe1m...", 0xFFE0, 0x0010); flush();
            if (page_load(page, sub, err, sizeof err) != 0){ snprintf(msg, sizeof msg, "chyba: %s", err); msg_until = now_ms() + 4000; }
            else { g_scroll = 0; }
            page_t = now_ms(); need_load = 0; shown_until = now_ms() + 2500;
            FILE *wf = fopen(CFG_FILE, "w"); if (wf){ fprintf(wf, "%d %d\n", page, g_zoom); fclose(wf); }
        }
        draw_image();
        long t = now_ms();
        if (ntyped){
            char s[16]; snprintf(s, sizeof s, "P %s%s", typed, ntyped == 1 ? "__" : ntyped == 2 ? "_" : "");
            label(4, 4, s, 0x0000, 0xFFE0);
        } else if (t < shown_until){
            char s[40]; int ns = strlen(g_subs[page]);
            char *cur = strchr(g_subs[page], sub ? sub : 'A');
            if (ns > 1 && cur) snprintf(s, sizeof s, "%d  %d/%d", page, (int)(cur - g_subs[page]) + 1, ns);
            else snprintf(s, sizeof s, "%d", page);
            label(4, 4, s, 0xFFFF, 0x0010);
        }
        if (t < msg_until) label(4, FB_H - 22, msg, 0xFFFF, 0xA000);
        flush();

        int ev = input_wait(ntyped ? 500 : 1000);
        t = now_ms();
        if (ntyped && t - typed_t > 4000){ ntyped = 0; typed[0] = 0; }          // nedopsane cislo zapomenout
        if (ev == K_NONE){
            if (t - page_t > REFRESH_MS) need_load = 1;
            if (t - list_t > LIST_MS){ list_load(); list_t = now_ms(); }
            continue;
        }
        shown_until = t + 2500;
        int nsub = strlen(g_subs[page]);
        char *sp = sub ? strchr(g_subs[page], sub) : NULL;
        switch (ev){
            case K_EXIT: goto out;
            case K_DIGIT:
                if (ntyped == 0 && g_digit == 0) break;                   // stranky jsou 100-999
                typed[ntyped++] = '0' + g_digit; typed[ntyped] = 0; typed_t = t;
                if (ntyped == 3){ page = atoi(typed); sub = 0; ntyped = 0; typed[0] = 0; need_load = 1; }
                break;
            case K_BACK:
                if (ntyped){ typed[--ntyped] = 0; typed_t = t; }
                else { page = page_step(page, -1); sub = 0; need_load = 1; }
                break;
            case K_ENTER: case K_NEXT: page = page_step(page, 1); sub = 0; need_load = 1; ntyped = 0; typed[0] = 0; break;
            case K_PREV: page = page_step(page, -1); sub = 0; need_load = 1; break;
            case T_SWL: page = page_step(page, -1); sub = 0; need_load = 1; break;   // svih doleva = predchozi stranka
            case T_SWR: page = page_step(page, 1); sub = 0; need_load = 1; break;    // svih doprava = dalsi stranka
            case T_SWU: case T_SWD:                       // svih nahoru = dalsi, dolu = predchozi podstranka
                if (g_zoom) break;                        // v rezimu 1:1 je svisly tah posun
                if (nsub > 1){
                    if (ev == T_SWU){ sp = sp && sp[1] ? sp + 1 : g_subs[page]; }
                    else { sp = sp && sp > g_subs[page] ? sp - 1 : g_subs[page] + nsub - 1; }
                    sub = *sp; need_load = 1;
                }
                break;
            case K_SUBN: case K_DOWN:
                if (ev == K_DOWN && g_zoom && g_scroll < g_ih - FB_H){ g_scroll += 24; break; }
                if (nsub > 1){ sp = sp && sp[1] ? sp + 1 : g_subs[page]; sub = *sp; need_load = 1; }
                break;
            case K_SUBP: case K_UP:
                if (ev == K_UP && g_zoom && g_scroll > 0){ g_scroll -= 24; break; }
                if (nsub > 1){ sp = sp && sp > g_subs[page] ? sp - 1 : g_subs[page] + nsub - 1; sub = *sp; need_load = 1; }
                break;
            case K_ZOOM: g_zoom = !g_zoom; g_scroll = 0; break;
            case T_DRAG: if (g_zoom){ g_scroll -= g_drag; } g_drag = 0; break;
            case T_TAP: {
                int ix, iy; scr_to_img(g_tap_x, g_tap_y, &ix, &iy);
                int go = 0, best = 1 << 30;                     // nejblizsi odkaz do 10 px (prst je nepresny)
                for (int i = 0; i < g_nlinks; i++){
                    int dx = ix < g_links[i].x1 ? g_links[i].x1 - ix : ix > g_links[i].x2 ? ix - g_links[i].x2 : 0;
                    int dy = iy < g_links[i].y1 ? g_links[i].y1 - iy : iy > g_links[i].y2 ? iy - g_links[i].y2 : 0;
                    int d = dx * dx + dy * dy;
                    if (dx <= 10 && dy <= 10 && d < best){ best = d; go = g_links[i].page; }
                }
                if (go){ page = go; sub = 0; need_load = 1; }
                else if (g_tap_x < FB_W / 4){ page = page_step(page, -1); sub = 0; need_load = 1; }
                else if (g_tap_x > FB_W * 3 / 4){ page = page_step(page, 1); sub = 0; need_load = 1; }
                else if (nsub > 1){ sp = sp && sp[1] ? sp + 1 : g_subs[page]; sub = *sp; need_load = 1; }
                else need_load = 1;                                          // stred = obnovit
                break;
            }
        }
    }
out:
    for (int i = 0; i < g_nin; i++) close(g_in[i]);
    printf("[BYE]\n"); FL();
}
#ifndef TT_HOSTTEST
int main(void){ _init(); return 0; }
#endif
