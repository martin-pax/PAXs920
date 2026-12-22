// winamp2.c - MP3 prehravac pro PAX S920 s grafikou klasickeho Winampu 2.x
// --------------------------------------------------------------------------
// * Skin = libovolny klasicky Winamp 2 skin (.wsz = zip s BMP), nacita se za behu:
//     /mnt/sdcard/winamp/*.wsz, /data/app/MAINAPP/lib/so/*.wsz (vedle winamp.so), /data/app/MAINAPP/winamp/*.wsz  (F = dalsi skin)
//   Souradnice sprajtu podle Webamp (github.com/captbaritone/webamp, MIT).
//   Bez skinu se kresli jednoduchy vestaveny vzhled.
// * Hudba: /mnt/sdcard/mp3 (rekurzivne), /data/app/MAINAPP/rockbox, /data/app/MAINAPP/mp3
// * Zvuk: libmad (celociselny, FPM_ARM - PAX nema FPU; minimp3 v plovouci carce na 320 kb/s nestihal)
//   -> linearni prevzorkovani (fixed point) na 32 kHz stereo -> OSS /dev/snd/dsp
//   (puvodni winamp.c chrastil: 44,1 kHz se nepreevzorkovaly, mono se kopirovalo jako stereo,
//    48 kHz nejblizsim sousedem, ignorovane castecne zapisy)
// * Obraz: na sirku 320x240 (fb nativne), hlavni okno 275x116 nahore, playlist pod nim.
// Build: ./winamp2RUN.sh  (arm-none-eabi-gcc -static, puff.c z textCZ)
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <stdarg.h>
#include <linux/input.h>
#ifndef WA_HOST
#include <linux/soundcard.h>
#include <elf.h>
#include <link.h>
#endif

#ifdef WA_MINIMP3
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
#else
#include "fixed.h"
#include "stream.h"
#include "frame.h"
#include "synth.h"
#define MINIMP3_MAX_SAMPLES_PER_FRAME (1152 * 2)
#endif
#include "font8x8_basic.h"

int puff(unsigned char *dest, unsigned long *destlen, const unsigned char *source, unsigned long *sourcelen);

#define FB_W 320
#define FB_H 240
#define WX 22                      // levy okraj hlavniho okna (320-275)/2
#define DSP_RATE 32000
#define SD_DIR "/mnt/sdcard"
#define APP_DIR "/data/app/MAINAPP"
#define CFG_PATH APP_DIR "/winamp.cfg"

#define SC_1 2
#define SC_2 3
#define SC_3 4
#define SC_4 5
#define SC_5 6
#define SC_6 7
#define SC_7 8
#define SC_8 9
#define SC_9 10
#define SC_0 11
#define SC_YEL 14
#define SC_ENTER 28
#define SC_ALPHA 69
#define SC_FUNC 102
#define SC_ESC 223

static inline void FL(void){ fflush(stdout); }
#define LOG_PATH "/tmp/winamp.log"
static volatile const char *g_step = "start";
static void present(void);
static void step(const char *s);
// ms od startu programu: tv_sec * 1000 v 32bit long preteka (znamenko se meni kazdych ~24,8 dne
// -> porovnani s 0 / casovace prestaly fungovat). Od startu zacina na >= 1000 ms.
static long now_ms(void){ static long t0 = 0; struct timeval tv; gettimeofday(&tv, NULL); if (!t0) t0 = (long)tv.tv_sec - 1; return ((long)tv.tv_sec - t0) * 1000L + tv.tv_usec / 1000; }

// ======================= framebuffer =======================
static uint16_t *g_fb;
static uint16_t g_back[FB_W * FB_H];
#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
// kreslime do "cile": na sirku primo g_back (320x240), na vysku do platna 275x366 (okno Winampu 1:1),
// ktere se zmensi na 240x320 (g_lg) a otoci do framebufferu
#define CV_W 275
#define CV_H 366
static uint16_t g_cv[CV_W * CV_H], g_lg[240 * 320];
static uint16_t *g_tgt = g_back; static int g_tw = FB_W, g_th = FB_H;
static int g_portrait = 1, g_ox = WX;
static void target(uint16_t *b, int w, int h){ g_tgt = b; g_tw = w; g_th = h; }
static inline void px(int x, int y, uint16_t c){ if ((unsigned)x < (unsigned)g_tw && (unsigned)y < (unsigned)g_th) g_tgt[y * g_tw + x] = c; }
static void fill(int x0, int y0, int w, int h, uint16_t c){ for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) px(x, y, c); }
static void text8(int x, int y, const char *s, uint16_t c, int maxw){
    for (int n = 0; *s && (maxw <= 0 || n + 8 <= maxw); s++, n += 8, x += 8){
        unsigned ch = (unsigned char)*s; if (ch < 32 || ch > 127) ch = '?';
        for (int r = 0; r < 8; r++){ uint8_t b = font8x8_basic[ch - 32][r]; for (int k = 0; k < 8; k++) if (b & (1 << k)) px(x + k, y + r, c); }
    }
}
static void present(void){ if (g_fb) memcpy(g_fb, g_back, sizeof g_back); }
// platno 275x366 -> 240x320 (prumer 2x2 sousedu = mirne vyhlazeni)
static inline uint16_t avg4(uint16_t a, uint16_t b, uint16_t c, uint16_t d){
    int r = ((a >> 11) + (b >> 11) + (c >> 11) + (d >> 11) + 2) >> 2;
    int g = (((a >> 5) & 63) + ((b >> 5) & 63) + ((c >> 5) & 63) + ((d >> 5) & 63) + 2) >> 2;
    int bl = ((a & 31) + (b & 31) + (c & 31) + (d & 31) + 2) >> 2;
    return (uint16_t)(r << 11 | g << 5 | bl);
}
static void scale_canvas(void){
    for (int y = 0; y < 320; y++){
        int sy = y * CV_H / 320, sy2 = sy + 1 < CV_H ? sy + 1 : sy;
        const uint16_t *r1 = g_cv + sy * CV_W, *r2 = g_cv + sy2 * CV_W;
        for (int x = 0; x < 240; x++){
            int sx = x * CV_W / 240, sx2 = sx + 1 < CV_W ? sx + 1 : sx;
            g_lg[y * 240 + x] = avg4(r1[sx], r1[sx2], r2[sx], r2[sx2]);
        }
    }
}
// logicky obraz na vysku 240x320 -> framebuffer 320x240 (jako wifi update: fb_x = 319 - ly, fb_y = lx)
static void rotate_lg(void){
    for (int ly = 0; ly < 320; ly++){ const uint16_t *src = g_lg + ly * 240; int fx = 319 - ly;
        for (int lx = 0; lx < 240; lx++) g_back[lx * FB_W + fx] = src[lx]; }
}
#define SCX(v) ((v) * 240 / CV_W)          // souradnice platna -> logicke na vysku
#define SCY(v) ((v) * 320 / CV_H)
// postup nacitani: na displej (radek pod nadpisem) i do logu
static int g_step_y = 96;
static void step(const char *s){
    g_step = s;
    printf("[STEP] %s\n", s); FL();
    if (g_step_y < 230){ text8(16, g_step_y, s, RGB(180, 180, 200), 300); g_step_y += 10; present(); }
}
static void on_crash(int sig){
    printf("[CRASH] signal %d during: %s\n", sig, (const char *)g_step); FL();
    char b[80]; snprintf(b, sizeof b, "CRASH sig %d: %.40s", sig, (const char *)g_step);
    fill(0, 220, FB_W, 20, RGB(160, 0, 0)); text8(4, 226, b, RGB(255, 255, 255), 312); present();
    signal(sig, SIG_DFL); raise(sig);
}

// ======================= skin: zip + BMP =======================
typedef struct { int w, h; uint16_t *p; } img_t;
enum { S_MAIN, S_CBUTTONS, S_TITLEBAR, S_NUMBERS, S_TEXT, S_POSBAR, S_VOLUME, S_BALANCE,
       S_MONOSTER, S_PLAYPAUS, S_SHUFREP, S_PLEDIT, S_NUM };
static const char *SKIN_FILE[S_NUM] = { "main.bmp", "cbuttons.bmp", "titlebar.bmp", "numbers.bmp", "text.bmp",
    "posbar.bmp", "volume.bmp", "balance.bmp", "monoster.bmp", "playpaus.bmp", "shufrep.bmp", "pledit.bmp" };
static img_t g_sk[S_NUM];
static int g_skin_ok = 0;
static uint16_t g_vis[24];                         // VISCOLOR.TXT
static uint16_t g_pl_norm, g_pl_cur, g_pl_bg, g_pl_sel;   // PLEDIT.TXT
static char g_skin_name[64] = "";

static uint32_t rd32(const uint8_t *p){ return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p){ return p[0] | p[1] << 8; }

// BMP (1/4/8/24/32 bit, BI_RGB) -> RGB565
static int bmp_decode(const uint8_t *d, size_t n, img_t *im){
    if (n < 54 || d[0] != 'B' || d[1] != 'M') return -1;
    uint32_t off = rd32(d + 10), hs = rd32(d + 14);
    int w = (int32_t)rd32(d + 18), h = (int32_t)rd32(d + 22), bpp = rd16(d + 28), comp = rd32(d + 30);
    if (w <= 0 || w > 2048 || h == 0 || h > 2048 || h < -2048) return -1;
    if (!(comp == 0 || (comp == 1 && bpp == 8) || (comp == 2 && bpp == 4))) return -1;
    int flip = h > 0; if (h < 0) h = -h;
    uint32_t ncol = rd32(d + 46); if (bpp <= 8 && !ncol) ncol = 1u << bpp;
    const uint8_t *pal = d + 14 + hs;
    if (comp){                                      // RLE8 / RLE4 (base-2.91 skin) -> indexy
        uint8_t *ix = calloc(w * h, 1); if (!ix || off >= n) { free(ix); return -1; }
        size_t i = off; int x = 0, y = 0;            // y = radek od spodu
        while (i + 1 < n && y < h){
            int c = d[i], v = d[i + 1]; i += 2;
            if (c){ for (int k = 0; k < c; k++, x++) if (x < w) ix[y * w + x] = comp == 1 ? v : (k & 1 ? v & 15 : v >> 4); }
            else if (v == 0){ x = 0; y++; }
            else if (v == 1) break;
            else if (v == 2){ if (i + 1 >= n) break; x += d[i]; y += d[i + 1]; i += 2; }
            else {
                for (int k = 0; k < v; k++, x++){
                    int b = comp == 1 ? (i + k < n ? d[i + k] : 0) : (i + k / 2 < n ? (k & 1 ? d[i + k / 2] & 15 : d[i + k / 2] >> 4) : 0);
                    if (x < w) ix[y * w + x] = b;
                }
                int bytes = comp == 1 ? v : (v + 1) / 2; i += (bytes + 1) & ~1;
            }
        }
        im->w = w; im->h = h; im->p = malloc(w * h * 2);
        if (!im->p){ free(ix); return -1; }
        for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++){
            int idx = ix[(flip ? h - 1 - yy : yy) * w + xx]; if ((uint32_t)idx >= ncol) idx = 0;
            im->p[yy * w + xx] = RGB(pal[idx * 4 + 2], pal[idx * 4 + 1], pal[idx * 4]);
        }
        free(ix);
        return 0;
    }
    int stride = ((w * bpp + 31) / 32) * 4;
    if (off + (size_t)stride * h > n) return -1;
    im->w = w; im->h = h; im->p = malloc(w * h * 2);
    if (!im->p) return -1;
    for (int y = 0; y < h; y++){
        const uint8_t *row = d + off + (size_t)stride * (flip ? h - 1 - y : y);
        for (int x = 0; x < w; x++){
            int r, g, b;
            if (bpp == 24){ b = row[x * 3]; g = row[x * 3 + 1]; r = row[x * 3 + 2]; }
            else if (bpp == 32){ b = row[x * 4]; g = row[x * 4 + 1]; r = row[x * 4 + 2]; }
            else {
                int idx = bpp == 8 ? row[x] : bpp == 4 ? (row[x >> 1] >> ((x & 1) ? 0 : 4)) & 15 : (row[x >> 3] >> (7 - (x & 7))) & 1;
                if ((uint32_t)idx >= ncol) idx = 0;
                b = pal[idx * 4]; g = pal[idx * 4 + 1]; r = pal[idx * 4 + 2];
            }
            im->p[y * w + x] = RGB(r, g, b);
        }
    }
    return 0;
}

// minimalni ZIP: central directory, stored / deflate (puff)
static uint8_t *zip_get(const uint8_t *z, size_t zn, const char *want, size_t *outn){
    if (zn < 22) return NULL;
    size_t e = zn - 22;
    while (e > 0 && rd32(z + e) != 0x06054b50) e--;
    if (rd32(z + e) != 0x06054b50) return NULL;
    int cnt = rd16(z + e + 10); size_t cd = rd32(z + e + 16);
    for (int i = 0; i < cnt && cd + 46 <= zn; i++){
        if (rd32(z + cd) != 0x02014b50) break;
        int method = rd16(z + cd + 10), nl = rd16(z + cd + 28), xl = rd16(z + cd + 30), cl = rd16(z + cd + 32);
        uint32_t csz = rd32(z + cd + 20), usz = rd32(z + cd + 24), lho = rd32(z + cd + 42);
        char name[128]; int k = nl < 127 ? nl : 127; memcpy(name, z + cd + 46, k); name[k] = 0;
        cd += 46 + nl + xl + cl;
        const char *base = strrchr(name, '/'); base = base ? base + 1 : name;  // skin muze byt v podslozce
        if (strcasecmp(base, want)) continue;
        if (lho + 30 > zn) return NULL;
        size_t data = lho + 30 + rd16(z + lho + 26) + rd16(z + lho + 28);
        if (data + csz > zn || usz > 8 << 20) return NULL;
        uint8_t *out = malloc(usz + 1);
        if (!out) return NULL;
        if (method == 0){ memcpy(out, z + data, usz); }
        else if (method == 8){
            unsigned long dl = usz, sl = csz;
            if (puff(out, &dl, z + data, &sl) != 0){ free(out); return NULL; }
        } else { free(out); return NULL; }
        out[usz] = 0; *outn = usz;
        return out;
    }
    return NULL;
}

static uint16_t hexcol(const char *s, uint16_t def){
    while (*s && *s != '#') s++;
    if (*s != '#') return def;
    unsigned v; if (sscanf(s + 1, "%6x", &v) != 1) return def;
    return RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
}
static void skin_defaults(void){
    static const uint8_t DV[24][3] = { {0,0,0},{24,33,41},{239,49,16},{206,41,16},{214,90,0},{214,102,0},{214,115,0},{198,123,8},
        {222,165,24},{214,181,33},{189,222,41},{148,222,33},{41,206,16},{50,190,16},{57,181,16},{49,156,8},{41,148,0},{24,132,8},
        {255,255,255},{214,214,222},{181,189,189},{160,170,175},{148,156,165},{150,150,150} };
    for (int i = 0; i < 24; i++) g_vis[i] = RGB(DV[i][0], DV[i][1], DV[i][2]);
    g_pl_norm = RGB(0, 255, 0); g_pl_cur = RGB(255, 255, 255); g_pl_bg = RGB(0, 0, 0); g_pl_sel = RGB(0, 0, 198);
}
static void skin_free(void){ for (int i = 0; i < S_NUM; i++){ free(g_sk[i].p); g_sk[i].p = NULL; g_sk[i].w = g_sk[i].h = 0; } g_skin_ok = 0; }
static int skin_load(const char *path){
    skin_free(); skin_defaults();
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (16 << 20)){ fclose(f); return -1; }
    uint8_t *z = malloc(n);
    if (!z || fread(z, 1, n, f) != (size_t)n){ fclose(f); free(z); return -1; }
    fclose(f);
    int ok = 0;
    for (int i = 0; i < S_NUM; i++){
        size_t bn; uint8_t *b = zip_get(z, n, SKIN_FILE[i], &bn);
        if (!b && i == S_NUMBERS) b = zip_get(z, n, "nums_ex.bmp", &bn);
        if (b){ if (bmp_decode(b, bn, &g_sk[i]) == 0) ok++; free(b); }
    }
    size_t tn; char *t = (char *)zip_get(z, n, "viscolor.txt", &tn);
    if (t){
        char *p = t;
        for (int i = 0; i < 24 && *p; i++){
            int r, g, b;
            while (*p && !isdigit((unsigned char)*p)) p++;
            if (sscanf(p, "%d , %d , %d", &r, &g, &b) == 3 || sscanf(p, "%d,%d,%d", &r, &g, &b) == 3) g_vis[i] = RGB(r, g, b);
            while (*p && *p != '\n') p++;
        }
        free(t);
    }
    t = (char *)zip_get(z, n, "pledit.txt", &tn);
    if (t){
        for (char *l = strtok(t, "\r\n"); l; l = strtok(NULL, "\r\n")){
            if (!strncasecmp(l, "NormalBG", 8)) g_pl_bg = hexcol(l + 8, g_pl_bg);
            else if (!strncasecmp(l, "Normal", 6)) g_pl_norm = hexcol(l + 6, g_pl_norm);
            else if (!strncasecmp(l, "Current", 7)) g_pl_cur = hexcol(l + 7, g_pl_cur);
            else if (!strncasecmp(l, "SelectedBG", 10)) g_pl_sel = hexcol(l + 10, g_pl_sel);
        }
        free(t);
    }
    free(z);
    g_skin_ok = g_sk[S_MAIN].p != NULL && ok >= 6;
    const char *b = strrchr(path, '/'); snprintf(g_skin_name, sizeof g_skin_name, "%s", b ? b + 1 : path);
    printf("[SKIN] %s: %d/%d bitmaps -> %s\n", path, ok, S_NUM, g_skin_ok ? "OK" : "unusable"); FL();
    return g_skin_ok ? 0 : -1;
}
// sprite (sx,sy,w,h) z bitmapy -> (dx,dy); mimo bitmapu se nekresli
static void spr(int s, int sx, int sy, int w, int h, int dx, int dy){
    img_t *im = &g_sk[s]; if (!im->p) return;
    for (int y = 0; y < h; y++){
        if (sy + y < 0 || sy + y >= im->h) continue;
        for (int x = 0; x < w; x++){
            if (sx + x < 0 || sx + x >= im->w) continue;
            px(dx + x, dy + y, im->p[(sy + y) * im->w + sx + x]);
        }
    }
}

// ======================= playlist =======================
#define MAXTR 1500
typedef struct { char *path; char *name; } track_t;
static track_t g_tr[MAXTR];
static int g_ntr = 0;
static int is_mp3(const char *n){ const char *e = strrchr(n, '.'); return e && !strcasecmp(e, ".mp3"); }
static int is_url(const char *p){ return !strncasecmp(p, "http://", 7) || !strncasecmp(p, "https://", 8); }
static int g_nradio = 0;                           // stanice jsou v playlistu na zacatku (0 .. g_nradio-1)
static int tr_cmp(const void *a, const void *b){ return strcasecmp(((const track_t *)a)->path, ((const track_t *)b)->path); }
// ======================= internetove radio: predvolby =======================
// /data/app/MAINAPP/winamp/radio.txt: radky "Nazev|URL" (# = komentar). Kdyz chybi, zapise se vychozi seznam.
#define RADIO_TXT APP_DIR "/winamp/radio.txt"
static const char *RADIO_DEF =
    "# Internetova radia pro Winamp: Nazev|URL (MP3 stream, http i https)\n"
    "CRo Radiozurnal|https://rozhlas.stream/radiozurnal_mp3_128.mp3\n"
    "CRo Dvojka|https://rozhlas.stream/dvojka_mp3_128.mp3\n"
    "CRo Vltava|https://rozhlas.stream/vltava_mp3_128.mp3\n"
    "CRo Jazz|https://rozhlas.stream/jazz.mp3\n"
    "Radio Wave|https://rozhlas.stream/wave_mp3_128.mp3\n"
    "Evropa 2|https://ice.actve.net/fm-evropa2-128\n"
    "Frekvence 1|https://ice.actve.net/fm-frekvence1-128\n"
    "Radio Beat|https://icecast2.play.cz/radiobeat128.mp3\n"
    "Kiss|https://icecast4.play.cz/kiss128.mp3\n"
    "Signal radio|https://icecast1.play.cz/signal128.mp3\n"
    "Radio Vlna (SK)|https://stream.radiovlna.sk/vlna-hi.mp3\n"
    "MDR Sachsen (DE)|http://mdr-284280-1.cast.mdr.de/mdr/284280/1/mp3/high/stream.mp3\n"
    "Life Radio (AT)|https://stream.liferadio.at/liferadio/mp3-192/webseite/\n"
    "Radio PLUS Krakow (PL)|http://ic2.smcdn.pl/4070-1.mp3\n";
static void radio_add_line(char *l){
    l[strcspn(l, "\r\n")] = 0;
    char *bar = strchr(l, '|');
    if (l[0] == '#' || !bar || g_ntr >= MAXTR) return;
    *bar = 0;
    char *url = bar + 1; while (*url == ' ') url++;
    if (!is_url(url)) return;
    char nm[160]; snprintf(nm, sizeof nm, "R: %s", l);
    g_tr[g_ntr].path = strdup(url); g_tr[g_ntr].name = strdup(nm); g_ntr++;
}
// zavolat PRED skenovanim mp3 (stanice musi byt na zacatku playlistu)
static void radio_load(void){
    FILE *f = fopen(RADIO_TXT, "r");
    if (!f){
        mkdir(APP_DIR "/winamp", 0777);
        FILE *w = fopen(RADIO_TXT, "w"); if (w){ fputs(RADIO_DEF, w); fclose(w); }
        f = fopen(RADIO_TXT, "r");
    }
    char l[600];
    if (f){ while (fgets(l, sizeof l, f)) radio_add_line(l); fclose(f); }
    else { const char *p = RADIO_DEF; while (*p){ int n = strcspn(p, "\n"); snprintf(l, sizeof l, "%.*s", n, p); radio_add_line(l); p += n + (p[n] ? 1 : 0); } }
    g_nradio = g_ntr;
    printf("[RADIO] %d stanic\n", g_nradio); FL();
}
static void scan_dir(const char *dir, int depth){
    DIR *d = opendir(dir);
    if (depth == 0) printf("[SCAN] %s: %s\n", dir, d ? "open" : strerror(errno));
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && g_ntr < MAXTR){
        if (e->d_name[0] == '.') continue;
        char p[600]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        // bez stat(): stara glibc PAXu ho jako symbol nema (jen __xstat) -> d_type, jinak zkusit opendir
        int isdir = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN && !is_mp3(e->d_name)){ DIR *t = opendir(p); if (t){ closedir(t); isdir = 1; } }
        if (isdir){ if (depth < 4) scan_dir(p, depth + 1); }
        else if (is_mp3(e->d_name)){
            g_tr[g_ntr].path = strdup(p);
            char nm[256]; snprintf(nm, sizeof nm, "%s", e->d_name); char *x = strrchr(nm, '.'); if (x) *x = 0;
            g_tr[g_ntr].name = strdup(nm);
            g_ntr++;
        }
    }
    closedir(d);
}

// ======================= SD karta (OsMount pres libdl z /proc/self/maps) =======================
#ifndef WA_HOST
static void *maps_sym(const char *lib, const char *sym){
    FILE *f = fopen("/proc/self/maps", "r"); if (!f) return 0;
    char line[512]; uintptr_t base = 0;
    while (fgets(line, sizeof line, f)){
        unsigned long a, off; char perm[8];
        if (!strstr(line, lib)) continue;
        if (sscanf(line, "%lx-%*lx %7s %lx", &a, perm, &off) == 3 && off == 0){ base = a; break; }
    }
    fclose(f);
    if (!base) return 0;
    const ElfW(Ehdr) *eh = (const ElfW(Ehdr) *)base;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG)) return 0;
    const ElfW(Phdr) *ph = (const ElfW(Phdr) *)(base + eh->e_phoff);
    uintptr_t load = base, minv = (uintptr_t)-1; const ElfW(Dyn) *dyn = 0;
    for (int i = 0; i < eh->e_phnum; i++) if (ph[i].p_type == PT_LOAD && ph[i].p_vaddr < minv) minv = ph[i].p_vaddr;
    if (minv != (uintptr_t)-1) load = base - minv;
    for (int i = 0; i < eh->e_phnum; i++) if (ph[i].p_type == PT_DYNAMIC) dyn = (const ElfW(Dyn) *)(load + ph[i].p_vaddr);
    if (!dyn) return 0;
    uintptr_t hash = 0, symtab = 0, strtab = 0;
    for (const ElfW(Dyn) *d = dyn; d->d_tag != DT_NULL; d++){
        if (d->d_tag == DT_HASH) hash = d->d_un.d_ptr;
        if (d->d_tag == DT_SYMTAB) symtab = d->d_un.d_ptr;
        if (d->d_tag == DT_STRTAB) strtab = d->d_un.d_ptr;
    }
    if (!hash || !symtab || !strtab) return 0;
    if (hash < load) hash += load;
    if (symtab < load) symtab += load;
    if (strtab < load) strtab += load;
    unsigned nsym = ((const uint32_t *)hash)[1];
    const ElfW(Sym) *st = (const ElfW(Sym) *)symtab;
    for (unsigned i = 1; i < nsym; i++)
        if (st[i].st_shndx != SHN_UNDEF && st[i].st_value && !strcmp((const char *)strtab + st[i].st_name, sym))
            return (void *)(load + st[i].st_value);
    return 0;
}
static int sd_mounted(void){
    FILE *f = fopen("/proc/mounts", "r"); if (!f) return 0;
    char l[256]; int r = 0;
    while (!r && fgets(l, sizeof l, f)) r = strstr(l, " " SD_DIR " ") != NULL;
    fclose(f); return r;
}
static void sd_mount(void){
    if (sd_mounted()) return;
    mkdir(SD_DIR, 0777);
    void *(*p_dlopen)(const char *, int) = (void *(*)(const char *, int))maps_sym("libdl", "dlopen");
    void *(*p_dlsym)(void *, const char *) = (void *(*)(void *, const char *))maps_sym("libdl", "dlsym");
    if (!p_dlopen || !p_dlsym){ printf("[SD] libdl not found\n"); FL(); return; }
    void *h = p_dlopen("/usr/lib/libosal.so", 1);
    int (*os_mount)(const char *, const char *, const char *, unsigned long, const void *) =
        h ? (int (*)(const char *, const char *, const char *, unsigned long, const void *))p_dlsym(h, "OsMount") : 0;
    if (!os_mount){ printf("[SD] OsMount not found\n"); FL(); return; }
    const char *dev = access("/dev/block/mmcblk0p1", F_OK) == 0 ? "/dev/block/mmcblk0p1" : "/dev/block/mmcblk0";
    printf("[SD] OsMount %s -> %d\n", dev, os_mount(dev, SD_DIR, "vfat", 0, 0)); FL();
}
#else
static int sd_mounted(void){ return 0; }
#endif

// ======================= skiny na disku =======================
#define MAXSKIN 64
static char *g_skins[MAXSKIN]; static int g_nskin = 0, g_skin_idx = 0;
static void scan_skins(const char *dir){
    DIR *d = opendir(dir); if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && g_nskin < MAXSKIN){
        const char *x = strrchr(e->d_name, '.');
        if (!x || (strcasecmp(x, ".wsz") && strcasecmp(x, ".zip"))) continue;
        char p[600]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        g_skins[g_nskin++] = strdup(p);
    }
    closedir(d);
}

// ======================= zvuk =======================
static int g_dsp = -1;
static int g_volume = 80;                          // 0..100
static void dsp_open(void){
    if (g_dsp >= 0) return;
#ifdef WA_HOST
    g_dsp = open(getenv("WA_DSPOUT") ? getenv("WA_DSPOUT") : "/dev/null", O_WRONLY | O_CREAT | O_TRUNC, 0644);
#else
    g_dsp = open("/dev/snd/dsp", O_WRONLY);
    if (g_dsp < 0) g_dsp = open("/dev/dsp", O_WRONLY);
    if (g_dsp < 0){ perror("[DSP] open"); return; }
    int frag = (16 << 16) | 12;                    // 16 x 4 KB = ~0,5 s rezerva proti vypadkum
    ioctl(g_dsp, SNDCTL_DSP_SETFRAGMENT, &frag);
    int fmt = AFMT_S16_LE, ch = 2, rate = DSP_RATE;
    ioctl(g_dsp, SNDCTL_DSP_SETFMT, &fmt);
    ioctl(g_dsp, SNDCTL_DSP_CHANNELS, &ch);
    ioctl(g_dsp, SNDCTL_DSP_SPEED, &rate);
    audio_buf_info bi; memset(&bi, 0, sizeof bi); ioctl(g_dsp, SNDCTL_DSP_GETOSPACE, &bi);
    printf("[DSP] fmt %d ch %d rate %d, buffer %d frags x %d B\n", fmt, ch, rate, bi.fragstotal, bi.fragsize); FL();
#endif
}
static void dsp_close(void){ if (g_dsp >= 0){ close(g_dsp); g_dsp = -1; } }
static void dsp_write(const int16_t *s, int frames){
    const uint8_t *p = (const uint8_t *)s; size_t left = (size_t)frames * 4;
    while (left > 0 && g_dsp >= 0){
        ssize_t w = write(g_dsp, p, left);
        if (w < 0){ if (errno == EINTR) continue; break; }
        p += w; left -= w;
    }
#ifdef WA_HOST
    if (getenv("WA_REALTIME")) usleep((useconds_t)((long long)frames * 1000000 / DSP_RATE));   // test na PC: tempo jako zvukovka
#endif
}

// prevzorkovani (linearni, 16.16) libovolne fs -> 32 kHz stereo; stav mezi ramci
static uint32_t g_rs_pos;                          // pozice v 16.16 vuci aktualnimu bloku
static int16_t g_rs_last[2];
static int resample(const int16_t *in, int frames, int ch, int hz, int16_t *out, int maxout){
    uint32_t step = (uint32_t)(((uint64_t)hz << 16) / DSP_RATE);
    int n = 0, vol = g_volume * g_volume * 256 / 10000;      // kvadraticka hlasitost, 0..256
    while (n < maxout){
        int i = g_rs_pos >> 16; uint32_t fr = g_rs_pos & 0xFFFF;
        if (i >= frames) break;
        int l0, r0, l1, r1;
        if (i == 0){ l0 = g_rs_last[0]; r0 = g_rs_last[1]; }
        else { l0 = in[(i - 1) * ch]; r0 = in[(i - 1) * ch + ch - 1]; }
        l1 = in[i * ch]; r1 = in[i * ch + ch - 1];
        int l = l0 + (int)(((int64_t)(l1 - l0) * fr) >> 16), r = r0 + (int)(((int64_t)(r1 - r0) * fr) >> 16);
        out[n * 2] = (int16_t)((l * vol) >> 8); out[n * 2 + 1] = (int16_t)((r * vol) >> 8);
        n++; g_rs_pos += step;
    }
    g_rs_pos -= (uint32_t)frames << 16;
    if (frames > 0){ g_rs_last[0] = in[(frames - 1) * ch]; g_rs_last[1] = in[(frames - 1) * ch + ch - 1]; }
    return n;
}

// ======================= spektrum (16 bodu FFT by bylo malo -> 128bod. fixed-point FFT) =======================
#define FFT_N 128
static int16_t g_vis_buf[FFT_N];                   // posledni mono vzorky
static uint8_t g_bars[19], g_peaks[19]; static int g_peak_hold[19];
static void fft_bars(void){
    static int32_t re[FFT_N], im[FFT_N];
    static int16_t cs[FFT_N / 2], sn[FFT_N / 2]; static int init = 0;
    if (!init){                                    // tabulka sin/cos bez libm (rotace v Q14)
        int32_t c = 16384, s = 0; const int32_t C = 16364, S = 804;   // cos/sin(2*pi/128) * 16384
        for (int k = 0; k < FFT_N / 2; k++){ cs[k] = c; sn[k] = s; int32_t c2 = (c * C - s * S) >> 14, s2 = (c * S + s * C) >> 14; c = c2; s = s2; }
        init = 1;
    }
    for (int i = 0; i < FFT_N; i++){
        int j = 0; for (int b = 0; b < 7; b++) if (i & (1 << b)) j |= 1 << (6 - b);
        int w = (i < FFT_N / 2) ? i : FFT_N - 1 - i;                 // hrube okno (trojuhelnik)
        re[j] = g_vis_buf[i] * w / (FFT_N / 2); im[j] = 0;
    }
    for (int len = 2; len <= FFT_N; len <<= 1){
        int half = len >> 1, st = FFT_N / len;
        for (int i = 0; i < FFT_N; i += len)
            for (int k = 0; k < half; k++){
                int32_t c = cs[k * st], s = -sn[k * st];
                int32_t xr = re[i + k + half], xi = im[i + k + half];
                int32_t tr = (xr * c - xi * s) >> 14, ti = (xr * s + xi * c) >> 14;
                re[i + k + half] = (re[i + k] - tr) >> 1; im[i + k + half] = (im[i + k] - ti) >> 1;
                re[i + k] = (re[i + k] + tr) >> 1; im[i + k] = (im[i + k] + ti) >> 1;
            }
    }
    static const uint8_t edge[20] = { 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 17, 20, 24, 29, 35, 42, 50, 58, 64 };
    for (int b = 0; b < 19; b++){
        int32_t m = 0;
        for (int k = edge[b]; k < edge[b + 1]; k++){ int32_t a = abs(re[k]) + abs(im[k]); if (a > m) m = a; }
        int h = 0; while (m > 2 && h < 16){ m = (m * 3) >> 2; h++; }        // ~log
        h = h > 2 ? h - 2 : 0; if (h > 16) h = 16;
        if (h >= g_bars[b]) g_bars[b] = h; else if (g_bars[b] > 0) g_bars[b]--;
        if (h >= g_peaks[b]){ g_peaks[b] = h; g_peak_hold[b] = 8; } else if (g_peak_hold[b] > 0) g_peak_hold[b]--; else if (g_peaks[b] > 0) g_peaks[b]--;
    }
}


// ======================= internetove radio: stahovani (jako VideoTEST) =======================
// Sitovy proces (fork ze zvukoveho procesu) cte stream (textCZ/https_get.c: http i https, presmerovani,
// ICY), odstrani ICY metadata a uklada kousky po 16 KB (~1 s) do /tmp/radio/cNNNNNN.mp3, nejvys ~30 s dopredu.
// Zvukovy proces je cte poporade a maze; na zacatku a po vypadku pocka na 3 kousky. Pri vypadku spojeni
// se sitovy proces sam znovu pripoji. Nazev skladby (StreamTitle) zapisuje do /tmp/radio/title.txt.
#define RDIR "/tmp/radio"
#define R_CHUNK 16384
#define R_MAXQ 30
#define R_PREFILL 3
typedef struct web_stream web_stream_t;
web_stream_t *web_stream_open(const char *url, const char *extra_hdr, char *err, int errlen);
int web_stream_read(web_stream_t *s, char *b, int n);
int web_stream_metaint(web_stream_t *s);
const char *web_stream_name(web_stream_t *s);
void web_stream_close(web_stream_t *s);
static void r_clear(void){
    mkdir(RDIR, 0777);
    DIR *d = opendir(RDIR); if (!d) return;
    struct dirent *e; char p[300];
    while ((e = readdir(d))) if (e->d_name[0] != '.'){ snprintf(p, sizeof p, RDIR "/%s", e->d_name); unlink(p); }
    closedir(d);
}
static int r_count(void){
    DIR *d = opendir(RDIR); if (!d) return 0;
    struct dirent *e; int n = 0;
    while ((e = readdir(d))) if (e->d_name[0] == 'c') n++;
    closedir(d);
    return n;
}
static void r_put(const char *name, const char *fmt, ...){
    char b[300], tmp[64], fin[64]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    snprintf(tmp, sizeof tmp, RDIR "/%s.tmp", name); snprintf(fin, sizeof fin, RDIR "/%s.txt", name);
    FILE *f = fopen(tmp, "w"); if (!f) return; fputs(b, f); fclose(f); rename(tmp, fin);
}
static void r_get(const char *name, char *out, int n){
    char fin[64]; snprintf(fin, sizeof fin, RDIR "/%s.txt", name);
    out[0] = 0; FILE *f = fopen(fin, "r"); if (!f) return;
    if (!fgets(out, n, f)) out[0] = 0; fclose(f); out[strcspn(out, "\r\n")] = 0;
}
// UTF-8 / Latin-1 -> ASCII (pismo skinu zna jen ASCII): cesky a slovensky bez diakritiky
static void to_ascii(const char *in, char *out, int on){
    static const char *MAP[][2] = { {"á","a"},{"č","c"},{"ď","d"},{"é","e"},{"ě","e"},{"í","i"},{"ň","n"},{"ó","o"},{"ř","r"},
        {"š","s"},{"ť","t"},{"ú","u"},{"ů","u"},{"ý","y"},{"ž","z"},{"Á","A"},{"Č","C"},{"Ď","D"},{"É","E"},{"Ě","E"},{"Í","I"},
        {"Ň","N"},{"Ó","O"},{"Ř","R"},{"Š","S"},{"Ť","T"},{"Ú","U"},{"Ů","U"},{"Ý","Y"},{"Ž","Z"},{"ä","a"},{"ö","o"},{"ü","u"},
        {"Ä","A"},{"Ö","O"},{"Ü","U"},{"ß","ss"},{"ł","l"},{"Ł","L"},{"ľ","l"},{"Ľ","L"},{"ĺ","l"},{"ô","o"},{"ŕ","r"},{"ą","a"},
        {"ę","e"},{"ś","s"},{"ć","c"},{"ń","n"},{"ź","z"},{"ż","z"} };
    int k = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && k < on - 1;){
        if (*p < 128){ out[k++] = *p++; continue; }
        int hit = 0;
        for (unsigned m = 0; m < sizeof MAP / sizeof MAP[0]; m++){
            size_t l = strlen(MAP[m][0]);
            if (!strncmp((const char *)p, MAP[m][0], l)){ for (const char *r = MAP[m][1]; *r && k < on - 1; r++) out[k++] = *r; p += l; hit = 1; break; }
        }
        if (hit) continue;
        int len = *p >= 0xF0 ? 4 : *p >= 0xE0 ? 3 : *p >= 0xC0 ? 2 : 1;
        out[k++] = '?'; while (len-- && *p) p++;
    }
    out[k] = 0;
}
static void net_meta(const char *m){
    const char *t = strstr(m, "StreamTitle='");
    if (!t) return;
    t += 13;
    const char *e = strstr(t, "';"); if (!e) e = t + strlen(t);
    char raw[256], asc[256]; int n = e - t; if (n > 255) n = 255;
    memcpy(raw, t, n); raw[n] = 0;
    to_ascii(raw, asc, sizeof asc);
    r_put("title", "%s", asc);
}
static void net_main(const char *url){
    static char buf[4096], meta[4096];
    char err[120], part[64];
    snprintf(part, sizeof part, RDIR "/part");
    int seq = 0;
    for (;;){
        if (getppid() == 1) _exit(0);
        r_put("status", "connecting");
        web_stream_t *ws = web_stream_open(url, "Icy-MetaData: 1\r\n", err, sizeof err);
        if (!ws){ printf("[RADIO] %s: %s\n", url, err); FL(); r_put("status", "error: %s", err); sleep(3); continue; }
        int mi = web_stream_metaint(ws);
        printf("[RADIO] pripojeno %s (metaint %d, %s)\n", url, mi, web_stream_name(ws)); FL();
        r_put("status", "ok");
        long until = mi; int mlen = -1, mpos = 0;
        FILE *pf = fopen(part, "wb"); long pn = 0;
        for (;;){
            if (getppid() == 1) _exit(0);
            int n = web_stream_read(ws, buf, sizeof buf);
            if (n <= 0) break;
            for (int i = 0; i < n;){
                if (mi && until == 0){                               // ICY metadata
                    if (mlen < 0){ mlen = (unsigned char)buf[i++] * 16; mpos = 0; if (!mlen){ until = mi; mlen = -1; } continue; }
                    int k = n - i; if (k > mlen - mpos) k = mlen - mpos;
                    if (mpos + k < (int)sizeof meta) memcpy(meta + mpos, buf + i, k);
                    mpos += k; i += k;
                    if (mpos == mlen){ meta[mpos < (int)sizeof meta ? mpos : (int)sizeof meta - 1] = 0; net_meta(meta); until = mi; mlen = -1; }
                    continue;
                }
                int k = n - i; if (mi && k > until) k = until;
                if (pf) fwrite(buf + i, 1, k, pf);
                pn += k; i += k; if (mi) until -= k;
                if (pn >= R_CHUNK && pf){
                    fclose(pf);
                    char cn[64]; snprintf(cn, sizeof cn, RDIR "/c%06d.mp3", seq++);
                    rename(part, cn);
                    pf = fopen(part, "wb"); pn = 0;
                    while (r_count() >= R_MAXQ){ if (getppid() == 1) _exit(0); usleep(200000); }
                }
            }
        }
        if (pf) fclose(pf);
        web_stream_close(ws);
        printf("[RADIO] spojeni skoncilo, znovu\n"); FL();
        r_put("status", "reconnecting");
        sleep(1);
    }
}
static pid_t g_net = -1;
static int g_radio = 0, g_rseq = 0, g_rbuf = 0, g_rcur = -1;
static FILE *g_rf;
static void radio_stop(void){
    if (g_net > 0){ kill(g_net, SIGKILL); waitpid(g_net, NULL, 0); g_net = -1; }
    if (g_rf){ fclose(g_rf); g_rf = NULL; }
    if (g_radio) r_clear();
    g_radio = 0;
}
static void radio_start(int i){
    radio_stop();
    r_clear();
    FL();
    pid_t p = fork();
    if (p == 0){
        if (g_dsp >= 0) close(g_dsp);
        setpriority(PRIO_PROCESS, 0, 5);              // stahovani ma mensi prioritu nez zvuk
        net_main(g_tr[i].path);
        _exit(0);
    }
    g_net = p; g_radio = 1; g_rseq = 0; g_rbuf = 1; g_rcur = i;
    printf("[RADIO] start %s -> pid %d\n", g_tr[i].path, (int)p); FL();
}
// jsou data k dekodovani? (vyrovnavaci pamet: na zacatku a po vypadku pockat na R_PREFILL kousku)
static int radio_ready(void){
    if (g_rf) return 1;
    if (g_rbuf){ if (r_count() < R_PREFILL) return 0; g_rbuf = 0; }
    char cn[64]; snprintf(cn, sizeof cn, RDIR "/c%06d.mp3", g_rseq);
    g_rf = fopen(cn, "rb");
    if (!g_rf){ g_rbuf = 1; return 0; }
    return 1;
}
static int radio_read(uint8_t *d, int max){
    for (int t = 0; t < 4; t++){
        if (!g_rf && !radio_ready()) return 0;
        int n = (int)fread(d, 1, max, g_rf);
        if (n > 0) return n;
        fclose(g_rf); g_rf = NULL;
        char cn[64]; snprintf(cn, sizeof cn, RDIR "/c%06d.mp3", g_rseq++); unlink(cn);
    }
    return 0;
}

// ======================= prehravani =======================
enum { ST_STOP, ST_PLAY, ST_PAUSE };
static int g_state = ST_STOP, g_cur = 0, g_sel = 0, g_top = 0;
static int g_shuffle = 0, g_repeat = 1;
static FILE *g_mf; static long g_fsize, g_data0;
#ifdef WA_MINIMP3
static mp3dec_t g_dec;
#define DEC_RESET() mp3dec_init(&g_dec)
#else
static struct mad_stream g_ms; static struct mad_frame g_mfr; static struct mad_synth g_msy;
static int g_mad_init = 0, g_eof_guard = 0;
static void DEC_RESET(void){
    if (g_mad_init){ mad_synth_finish(&g_msy); mad_frame_finish(&g_mfr); mad_stream_finish(&g_ms); }
    mad_stream_init(&g_ms); mad_frame_init(&g_mfr); mad_synth_init(&g_msy); g_mad_init = 1; g_eof_guard = 0;
}
#endif
static uint8_t g_in[16384 + 8]; static size_t g_inlen;   // +8 = MAD_BUFFER_GUARD
static int64_t g_perf_us, g_perf_samples;               // mereni: cas dekodovani vs. delka zvuku
static int64_t g_dsp_frames, g_rate_t0, g_rate_f0;       // mereni: kolik ramcu/s zvukovka skutecne odebira
static uint64_t g_samples; static int g_hz = 44100, g_ch = 2, g_kbps = 128;
static long g_total_sec = 0;
static char g_title[300];

static int synchsafe(const uint8_t *p){ return (p[0] & 127) << 21 | (p[1] & 127) << 14 | (p[2] & 127) << 7 | (p[3] & 127); }
// ID3v2: preskocit + vytahnout TPE1/TIT2 (latin1/utf8/utf16 -> ascii)
static void id3_text(const uint8_t *p, int n, char *out, int on){
    int enc = p[0], k = 0; p++; n--;
    if (enc == 1 || enc == 2){ int le = enc == 1 && n >= 2 && p[0] == 0xFF; if (enc == 1){ p += 2; n -= 2; }
        for (int i = 0; i + 1 < n && k < on - 1; i += 2){ int c = le ? p[i] | p[i + 1] << 8 : p[i] << 8 | p[i + 1]; if (!c) break; out[k++] = c < 128 ? c : '?'; } }
    else for (int i = 0; i < n && k < on - 1 && p[i]; i++){
        unsigned c = p[i];
        if (enc == 3 && c >= 0xC0){ int extra = c >= 0xE0 ? 2 : 1; i += extra; out[k++] = '?'; continue; }
        out[k++] = c < 128 ? c : '?';
    }
    out[k] = 0;
}
static long id3_parse(FILE *f, char *artist, char *title){
    uint8_t h[10]; artist[0] = title[0] = 0;
    if (fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3)){ fseek(f, 0, SEEK_SET); return 0; }
    int sz = synchsafe(h + 6), ver = h[3]; long end = 10 + sz + ((h[5] & 0x10) ? 10 : 0);
    int lim = sz < 65536 ? sz : 65536; uint8_t *t = malloc(lim);
    if (t && fread(t, 1, lim, f) == (size_t)lim && ver >= 3){
        for (int i = 0; i + 10 < lim;){
            int fs = ver == 4 ? synchsafe(t + i + 4) : (t[i + 4] << 24 | t[i + 5] << 16 | t[i + 6] << 8 | t[i + 7]);
            if (!t[i] || fs <= 0 || i + 10 + fs > lim) break;
            if (!memcmp(t + i, "TIT2", 4)) id3_text(t + i + 10, fs, title, 120);
            if (!memcmp(t + i, "TPE1", 4)) id3_text(t + i + 10, fs, artist, 120);
            i += 10 + fs;
        }
    }
    free(t);
    fseek(f, end, SEEK_SET);
    return end;
}
static void track_close(void){ if (g_mf){ fclose(g_mf); g_mf = NULL; } radio_stop(); }
static int track_open(int i){
    track_close();
    if (i < 0 || i >= g_ntr) return -1;
    if (is_url(g_tr[i].path)){                                   // internetove radio
        radio_start(i);
        g_fsize = g_data0 = 0;
        snprintf(g_title, sizeof g_title, "%s  [connecting]", g_tr[i].name + 3);
        DEC_RESET(); g_inlen = 0; g_samples = 0; g_rs_pos = 0; g_rs_last[0] = g_rs_last[1] = 0;
        g_total_sec = 0; g_cur = i;
        return 0;
    }
    g_mf = fopen(g_tr[i].path, "rb");
    if (!g_mf) return -1;
    fseek(g_mf, 0, SEEK_END); g_fsize = ftell(g_mf); fseek(g_mf, 0, SEEK_SET);
    char a[128], t[128];
    g_data0 = id3_parse(g_mf, a, t);
    if (t[0]) snprintf(g_title, sizeof g_title, "%d. %s%s%s", i + 1, a, a[0] ? " - " : "", t);
    else snprintf(g_title, sizeof g_title, "%d. %s", i + 1, g_tr[i].name);
    DEC_RESET(); g_inlen = 0; g_samples = 0; g_rs_pos = 0; g_rs_last[0] = g_rs_last[1] = 0;
    g_total_sec = 0; g_cur = i;
    printf("[PLAY] %s\n", g_tr[i].path); FL();
    return 0;
}
static int pick_next(int dir){
    if (!g_ntr) return -1;
    if (g_cur < g_nradio){                                   // radio: 4/6 prepina stanice dokola
        int n = g_cur + dir;
        if (n >= g_nradio) n = 0; if (n < 0) n = g_nradio - 1;
        return n;
    }
    int a = g_nradio, cnt = g_ntr - g_nradio;                // mp3: bez stanic
    if (cnt <= 0) return -1;
    if (g_shuffle && dir > 0) return a + rand() % cnt;
    int n = g_cur + dir;
    if (n >= g_ntr) return g_repeat ? a : -1;
    if (n < a) return g_ntr - 1;
    return n;
}
static void play(int i){ g_rate_t0 = 0; if (track_open(i) == 0){ g_state = ST_PLAY; dsp_open(); } else g_state = ST_STOP; }
static void stop(void){ track_close(); g_state = ST_STOP; dsp_close(); g_samples = 0; memset(g_bars, 0, sizeof g_bars); memset(g_peaks, 0, sizeof g_peaks); }
static long cur_sec(void){ return g_hz ? (long)(g_samples / g_hz) : 0; }
static void seek_frac(double fr){
    if (!g_mf || g_fsize <= g_data0) return;
    if (fr < 0) fr = 0; if (fr > 0.99) fr = 0.99;
    long pos = g_data0 + (long)((g_fsize - g_data0) * fr);
    fseek(g_mf, pos, SEEK_SET); g_inlen = 0; DEC_RESET();
    if (g_total_sec > 0) g_samples = (uint64_t)(fr * g_total_sec * g_hz);
}
static void seek_rel(int sec){
    if (!g_mf || g_total_sec <= 0) return;
    seek_frac((double)(cur_sec() + sec) / g_total_sec);
}
// dekoduje a prehraje ~1 ramec; vraci 0 = konec skladby
static int16_t g_pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
static int16_t g_out[MINIMP3_MAX_SAMPLES_PER_FRAME * 2];
static int64_t us_now(void){ struct timeval tv; gettimeofday(&tv, NULL); return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec; }
static void after_decode(int s, int64_t t0){
    g_perf_us += us_now() - t0; g_perf_samples += s;
    if (g_perf_samples >= (long)g_hz * 10){                   // kazdych ~10 s do logu
        int64_t audio_us = g_perf_samples * 1000000 / g_hz, now = us_now();
        printf("[PERF] decode %d%% of realtime (%d kbps, %d Hz, %d ch)\n", (int)(g_perf_us * 100 / audio_us), g_kbps, g_hz, g_ch);
        // rychlost prehravani: blokujici zapisy -> tempo zapisu = tempo, jakym DSP hraje
        if (g_rate_t0 && now > g_rate_t0){
            int64_t hz = (g_dsp_frames - g_rate_f0) * 1000000 / (now - g_rate_t0);
            printf("[RATE] DSP plays %d frames/s (expected %d) -> speed %d.%d%%\n", (int)hz, DSP_RATE,
                   (int)(hz * 100 / DSP_RATE), (int)(hz * 1000 / DSP_RATE % 10));
        }
        g_rate_t0 = now; g_rate_f0 = g_dsp_frames;
        FL();
        g_perf_us = g_perf_samples = 0;
    }
    if (!g_total_sec && g_kbps) g_total_sec = (long)((g_fsize - g_data0) * 8 / (g_kbps * 1000L));
    for (int i = 0; i < FFT_N; i++){ int k = i * s / FFT_N; g_vis_buf[i] = g_ch == 2 ? (g_pcm[k * 2] + g_pcm[k * 2 + 1]) / 2 : g_pcm[k]; }
    int n = resample(g_pcm, s, g_ch, g_hz, g_out, MINIMP3_MAX_SAMPLES_PER_FRAME);
    dsp_write(g_out, n); g_dsp_frames += n;
    g_samples += s;
}
#ifdef WA_MINIMP3
static int play_step(void){
    if (!g_mf) return 0;
    if (g_inlen < sizeof g_in / 2 && !feof(g_mf)) g_inlen += fread(g_in + g_inlen, 1, sizeof g_in - 8 - g_inlen, g_mf);
    if (g_inlen == 0) return 0;
    int64_t t0 = us_now();
    mp3dec_frame_info_t fi;
    int s = mp3dec_decode_frame(&g_dec, g_in, (int)g_inlen, g_pcm, &fi);
    if (fi.frame_bytes == 0){ if (feof(g_mf)) return 0; g_inlen = 0; return 1; }
    memmove(g_in, g_in + fi.frame_bytes, g_inlen - fi.frame_bytes); g_inlen -= fi.frame_bytes;
    if (s <= 0) return 1;
    g_hz = fi.hz; g_ch = fi.channels; if (fi.bitrate_kbps) g_kbps = fi.bitrate_kbps;
    after_decode(s, t0);
    return 1;
}
#else
static inline int16_t mad_s16(mad_fixed_t v){
    v += 1L << (MAD_F_FRACBITS - 16);
    if (v >= MAD_F_ONE) v = MAD_F_ONE - 1; else if (v < -MAD_F_ONE) v = -MAD_F_ONE;
    return (int16_t)(v >> (MAD_F_FRACBITS + 1 - 16));
}
static int play_step(void){
    if (!g_mf && !g_radio) return 0;
    for (int tries = 0; tries < 64; tries++){
        if (g_ms.buffer == NULL || g_ms.error == MAD_ERROR_BUFLEN){
            if (g_eof_guard) return 0;                            // konec souboru i s ochrannou mezerou
            if (g_radio && !radio_ready()){ usleep(20000); return 1; }   // radio: ceka se na data ze site
            size_t keep = 0;
            if (g_ms.next_frame){ keep = g_ms.bufend - g_ms.next_frame; memmove(g_in, g_ms.next_frame, keep); }
            size_t got = g_radio ? (size_t)radio_read(g_in + keep, (int)(sizeof g_in - 8 - keep))
                                 : fread(g_in + keep, 1, sizeof g_in - 8 - keep, g_mf);
            if (!g_radio && got == 0 && feof(g_mf)){ memset(g_in + keep, 0, 8); got = 8; g_eof_guard = 1; }   // MAD_BUFFER_GUARD
            g_inlen = keep + got;
            mad_stream_buffer(&g_ms, g_in, g_inlen);
            g_ms.error = MAD_ERROR_NONE;
        }
        int64_t t0 = us_now();
        if (mad_frame_decode(&g_mfr, &g_ms)){
            if (MAD_RECOVERABLE(g_ms.error)) continue;            // vadny ramec / ID3 smeti - preskocit
            if (g_ms.error == MAD_ERROR_BUFLEN) continue;          // docist
            return 0;
        }
        mad_synth_frame(&g_msy, &g_mfr);
        int s = g_msy.pcm.length, ch = g_msy.pcm.channels;
        const mad_fixed_t *L = g_msy.pcm.samples[0], *Rr = g_msy.pcm.samples[ch > 1 ? 1 : 0];
        if (ch > 1) for (int i = 0; i < s; i++){ g_pcm[i * 2] = mad_s16(L[i]); g_pcm[i * 2 + 1] = mad_s16(Rr[i]); }
        else for (int i = 0; i < s; i++) g_pcm[i] = mad_s16(L[i]);
        g_hz = g_msy.pcm.samplerate; g_ch = ch > 1 ? 2 : 1;
        if (g_mfr.header.bitrate) g_kbps = g_mfr.header.bitrate / 1000;
        after_decode(s, t0);
        return 1;
    }
    return 1;
}
#endif

// ======================= zvukovy proces =======================
// Zvuk bezi v samostatnem procesu (fork): jen dekoduje a zapisuje do DSP. Kresleni (na vysku
// zmenseni + otoceni) tak nemuze zvuk zdrzet - driv na vysku DSP dostavalo jen ~97 % dat = koktani.
// Spolecny stav ve sdilene pameti (mmap MAP_SHARED), prikazy pres kruhovou frontu.
enum { C_PLAY = 1, C_PAUSE, C_RESUME, C_STOP, C_SEEK, C_QUIT };
typedef struct {
    volatile int q_head, q_tail, q_cmd[16], q_arg[16];
    volatile int volume;
    volatile int state, cur, hz, ch, kbps, ended, title_seq;
    volatile long total_sec;
    volatile int64_t samples;
    char title[300];
    int16_t vis[FFT_N];
} shm_t;
static shm_t *S;
static pid_t g_child = -1;
static void cmd(int c, int arg){
    if (!S) return;
    int h = S->q_head, n = (h + 1) & 15;
    if (n == S->q_tail) return;                            // fronta plna (nemelo by nastat)
    S->q_cmd[h] = c; S->q_arg[h] = arg; S->q_head = n;
}
// radio: titulek = stanice + skladba (ICY StreamTitle) nebo stav spojeni / vyrovnavaci pameti
static void radio_title(int *last_title){
    static long next = 0; long t = now_ms();
    if (!g_radio || t < next) return;
    next = t + 500;
    char st[160], ti[256], nt[300];
    r_get("status", st, sizeof st); r_get("title", ti, sizeof ti);
    const char *name = g_tr[g_rcur].name + 3;
    if (strncmp(st, "ok", 2)) snprintf(nt, sizeof nt, "%s  [%s]", name, st[0] ? st : "connecting");
    else if (g_rbuf) snprintf(nt, sizeof nt, "%s  [buffering %d/%d]", name, r_count(), R_PREFILL);
    else if (ti[0]) snprintf(nt, sizeof nt, "%s: %s", name, ti);
    else snprintf(nt, sizeof nt, "%s", name);
    if (strcmp(nt, S->title)){ snprintf(S->title, sizeof S->title, "%s", nt); S->title_seq = ++*last_title; }
}
static void audio_child(void){
    pid_t parent = getppid();
    int last_title = 0;
    for (;;){
        while (S->q_tail != S->q_head){
            int t = S->q_tail, c = S->q_cmd[t], arg = S->q_arg[t]; S->q_tail = (t + 1) & 15;
            switch (c){
                case C_PLAY: g_rate_t0 = 0;
                    if (track_open(arg) == 0){ g_state = ST_PLAY; dsp_open(); }
                    else { g_state = ST_STOP; S->ended++; }
                    snprintf(S->title, sizeof S->title, "%s", g_title); S->title_seq = ++last_title; S->cur = arg; break;
                case C_PAUSE: if (g_state == ST_PLAY) g_state = ST_PAUSE; break;
                case C_RESUME: if (g_state == ST_PAUSE){ g_state = ST_PLAY; g_rate_t0 = 0; } break;
                case C_STOP: track_close(); g_state = ST_STOP; dsp_close(); g_samples = 0; break;
                case C_SEEK: seek_frac(arg / 10000.0); break;
                case C_QUIT: track_close(); dsp_close(); FL(); _exit(0);   // track_close zastavi i radio
            }
        }
        g_volume = S->volume;
        if (g_state == ST_PLAY){
            if (!play_step()){ track_close(); g_state = ST_STOP; S->ended++; }
        } else usleep(10000);
        S->state = g_state; S->samples = g_samples; S->hz = g_hz; S->ch = g_ch; S->kbps = g_kbps; S->total_sec = g_total_sec;
        memcpy(S->vis, g_vis_buf, sizeof S->vis);
        radio_title(&last_title);
        if (getppid() != parent){ radio_stop(); dsp_close(); _exit(0); }     // UI proces skoncil/spadl
    }
}
static int audio_start(void){
    S = mmap(NULL, sizeof(shm_t), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (S == MAP_FAILED){ S = NULL; return -1; }
    memset(S, 0, sizeof *S); S->volume = g_volume;
    FL();
    g_child = fork();
    if (g_child == 0){ audio_child(); _exit(0); }
    if (g_child < 0){ munmap(S, sizeof *S); S = NULL; return -1; }
    printf("[WINAMP] audio process %d\n", (int)g_child); FL();
    return 0;
}
// UI strana: prikazy + prevzeti stavu
static int g_last_ended = 0, g_last_title = 0;
static void ui_play(int i){ if (i < 0 || i >= g_ntr) return; cmd(C_PLAY, i); g_state = ST_PLAY; g_cur = i; g_samples = 0; }
static void ui_stop(void){ cmd(C_STOP, 0); g_state = ST_STOP; g_samples = 0; memset(g_bars, 0, sizeof g_bars); memset(g_peaks, 0, sizeof g_peaks); }
static void ui_pause(void){
    if (g_state == ST_PLAY){ cmd(C_PAUSE, 0); g_state = ST_PAUSE; }
    else if (g_state == ST_PAUSE){ cmd(C_RESUME, 0); g_state = ST_PLAY; }
    else ui_play(g_sel);
}
static void ui_seek_frac(double fr){ if (fr < 0) fr = 0; if (fr > 0.99) fr = 0.99; cmd(C_SEEK, (int)(fr * 10000)); }
static void ui_seek_rel(int sec){ if (g_total_sec > 0) ui_seek_frac((double)(cur_sec() + sec) / g_total_sec); }
// vraci 1, kdyz skladba dohrala (UI pak vybere dalsi)
static int ui_sync(void){
    if (!S || S->q_head != S->q_tail) return 0;            // prikaz jeste nezpracovan -> nechat lokalni stav
    g_state = S->state; g_samples = S->samples; g_hz = S->hz ? S->hz : 44100; g_ch = S->ch ? S->ch : 2;
    g_kbps = S->kbps; g_total_sec = S->total_sec; g_cur = S->cur;
    if (S->title_seq != g_last_title){ g_last_title = S->title_seq; snprintf(g_title, sizeof g_title, "%s", S->title); }
    memcpy(g_vis_buf, S->vis, sizeof g_vis_buf);
    S->volume = g_volume;
    if (S->ended != g_last_ended){ g_last_ended = S->ended; return 1; }
    return 0;
}

// ======================= kresleni =======================
static const char *FONT_ROW[3] = { "abcdefghijklmnopqrstuvwxyz\"@", "0123456789\x01.:()-'!_+\\/[]^&%,=$#", "\x02\x03\x04?*" };
static void txt5(int x, int y, const char *s, int maxch){            // TEXT.BMP 5x6
    for (int n = 0; *s && n < maxch; s++, n++, x += 5){
        int c = tolower((unsigned char)*s), row = 0, col = 30;
        if (c == '<' || c == '{') c = '['; if (c == '>' || c == '}') c = ']';
        for (int r = 0; r < 3; r++){ const char *p = strchr(FONT_ROW[r], c); if (p && c){ row = r; col = p - FONT_ROW[r]; break; } }
        if (c == ' ') { row = 0; col = 30; }
        spr(S_TEXT, col * 5, row * 6, 5, 6, x, y);
    }
}
static void digit(int d, int x, int y){ spr(S_NUMBERS, d * 9, 0, 9, 13, x, y); }

static long g_marq_t; static int g_marq_off;
static int g_no_sd = 0;                            // karta nepripojena -> hlaska v playlistu
static int g_btn_down = -1;                        // stisknute tlacitko (kresli se aktivni)
// Na vysku (240 px) je okno o 35 px uzsi: z hlavniho okna se vyrizne svisly pruh x 177..211
// (stereo vaha / balance a konec shuffle) a vse vpravo se posune doleva; shuffle se nekresli.
// Poloha 183 je doladena na originalni skin base-2.91 (popisek "kHz" konci na x=181).
#define CUT_X 183
#define CUT_W 35
static int g_cut = 0;                                   // 1 = uzke okno (na vysku)
static int mx(int x){ return (g_cut && x >= CUT_X) ? x - CUT_W : x; }
// sprite s vyriznutym pruhem: sloupce [cx, cx+CUT_W) sprite se vynechaji (cx relativne ke spritu)
static void spr_cut(int sh, int sx, int sy, int w, int h, int dx, int dy, int cx){
    if (!g_cut || cx >= w || cx + CUT_W <= 0){ spr(sh, sx, sy, w, h, dx, dy); return; }
    if (cx > 0) spr(sh, sx, sy, cx, h, dx, dy);
    spr(sh, sx + cx + CUT_W, sy, w - cx - CUT_W, h, dx + cx, dy);
}
// titulek se nereze (napis casto pres celou sirku) - zuzi se 275 -> 240 s prumerovanim sousedu
static void spr_squeeze(int sh, int sx, int sy, int w, int h, int dx, int dy, int nw){
    img_t *im = &g_sk[sh]; if (!im->p) return;
    for (int y = 0; y < h && sy + y < im->h; y++){
        const uint16_t *row = im->p + (sy + y) * im->w;
        for (int x = 0; x < nw; x++){
            int a = sx + x * w / nw, b = sx + ((x * w + w / 2) / nw); if (b >= sx + w) b = sx + w - 1;
            if (a >= im->w || b >= im->w) continue;
            uint16_t c = row[a] == row[b] ? row[a] : avg4(row[a], row[a], row[b], row[b]);
            px(dx + x, dy + y, c);
        }
    }
}
static void draw_main(long t){
    const int X = g_ox, Y = 0;
    spr_cut(S_MAIN, 0, 0, 275, 116, X, Y, CUT_X);
    if (g_cut) spr_squeeze(S_TITLEBAR, 27, 0, 275, 14, X, Y, 275 - CUT_W);
    else spr(S_TITLEBAR, 27, 0, 275, 14, X, Y);                    // aktivni titulek
    // indikator stavu
    spr(S_PLAYPAUS, g_state == ST_PLAY ? 0 : g_state == ST_PAUSE ? 9 : 18, 0, 9, 9, X + 26, Y + 28);
    if (g_state == ST_PLAY) spr(S_PLAYPAUS, 36, 0, 3, 9, X + 24, Y + 28);
    int pbw = g_cut ? 248 - CUT_W : 248;                           // sirka posuvniku pozice
    // cas
    if (g_state != ST_STOP){
        long s = cur_sec(); if (s > 5999) s = 5999;
        int mm = s / 60, ss = s % 60;
        if (g_state != ST_PAUSE || (t / 500) % 2){
            digit(mm / 10, X + 48, Y + 26); digit(mm % 10, X + 60, Y + 26);
            digit(ss / 10, X + 78, Y + 26); digit(ss % 10, X + 90, Y + 26);
        }
        // spektrum 19 sloupcu x 3 px, 16 radku
        for (int b = 0; b < 19; b++){
            for (int r = 0; r < g_bars[b]; r++) fill(X + 24 + b * 4, Y + 43 + 15 - r, 3, 1, g_vis[2 + 15 - r]);
            if (g_peaks[b] > 0) fill(X + 24 + b * 4, Y + 43 + 15 - g_peaks[b] + 1, 3, 1, g_vis[23]);
        }
        // kbps / khz
        char b[8]; snprintf(b, sizeof b, "%3d", g_kbps > 999 ? 999 : g_kbps); txt5(X + 111, Y + 43, b, 3);
        snprintf(b, sizeof b, "%2d", g_hz / 1000); txt5(X + 156, Y + 43, b, 2);
        // mono / stereo
        spr(S_MONOSTER, 29, g_ch == 1 ? 0 : 12, 27, 12, X + (g_cut ? CUT_X : 212), Y + 41);
        spr(S_MONOSTER, 0, g_ch == 2 ? 0 : 12, 29, 12, X + (g_cut ? CUT_X + 27 : 239), Y + 41);
        // pozice
        spr_cut(S_POSBAR, 0, 0, 248, 10, X + 16, Y + 72, CUT_X - 16);
        if (g_total_sec > 0){ long s2 = cur_sec(); if (s2 > g_total_sec) s2 = g_total_sec;
            spr(S_POSBAR, 248, 0, 29, 10, X + 16 + (int)(s2 * (pbw - 29) / g_total_sec), Y + 72); }
    } else {
        spr(S_MONOSTER, 29, 12, 27, 12, X + (g_cut ? CUT_X : 212), Y + 41); spr(S_MONOSTER, 0, 12, 29, 12, X + (g_cut ? CUT_X + 27 : 239), Y + 41);
    }
    // titulek skladby - bezici text (31 znaku, uzke okno 24)
    int nch = g_cut ? 24 : 31;
    const char *tt = g_state != ST_STOP ? g_title : (g_ntr ? g_tr[g_sel].name : "no mp3 found - see guide");
    char m[400]; int L = strlen(tt);
    if (L > nch){
        if (t - g_marq_t > 220){ g_marq_t = t; g_marq_off++; }
        snprintf(m, sizeof m, "%s  ***  %s", tt, tt); int per = L + 7; int o = g_marq_off % per;
        txt5(X + 111, Y + 27, m + o, nch);
    } else txt5(X + 111, Y + 27, tt, nch);
    // hlasitost (28 snimku po 15 px), jezdec
    int vf = g_volume * 27 / 100;
    spr(S_VOLUME, 0, vf * 15, 68, 13, X + 107, Y + 57);
    spr(S_VOLUME, 15, 422, 14, 11, X + 107 + g_volume * 54 / 100, Y + 58);
    if (!g_cut){ spr(S_BALANCE, 9, 0, 38, 13, X + 177, Y + 57); spr(S_BALANCE, 15, 422, 14, 11, X + 177 + 12, Y + 58); }
    // tlacitka
    static const int BX[6] = { 16, 39, 62, 85, 108, 136 }, BW[6] = { 23, 23, 23, 23, 22, 22 };
    for (int i = 0; i < 6; i++){
        int h = i == 5 ? 16 : 18;
        spr(S_CBUTTONS, BX[i] - 16 + (i == 5 ? -6 : 0), g_btn_down == i ? h : 0, BW[i], h, X + BX[i], Y + (i == 5 ? 89 : 88));
    }
    if (!g_cut) spr(S_SHUFREP, 28, g_shuffle ? 30 : 0, 47, 15, X + 164, Y + 89);
    spr(S_SHUFREP, 0, g_repeat ? 30 : 0, 28, 15, X + (g_cut ? CUT_X : 210), Y + 89);
    spr(S_SHUFREP, 23, 73, 23, 12, X + mx(242), Y + 58);           // PL tlacitko (zapnuto)
}
#define PL_Y 116
static int g_pl_rows = 7, g_pl_rowh = 9;
static int pl_w(void){ return g_cut ? 240 : 275; }     // sirka okna playlistu
static void pl_texts(void){
    const int X = g_ox, Y = PL_Y, tw = pl_w() - 37;
    for (int r = 0; r < g_pl_rows && g_top + r < g_ntr; r++){
        int i = g_top + r, y = Y + 21 + r * g_pl_rowh;
        char l[80]; snprintf(l, sizeof l, "%d. %s", i + 1, g_tr[i].name);
        text8(X + 14, y + (g_pl_rowh > 9), l, (i == g_cur && g_state != ST_STOP) ? g_pl_cur : g_pl_norm, tw);
    }
    if (!g_ntr) text8(X + 14, Y + 22, "MP3: SD:/mp3/", g_pl_norm, tw);
    if (g_no_sd && g_ntr < g_pl_rows) text8(X + 14, Y + 21 + (g_ntr ? g_ntr : 1) * g_pl_rowh + 4, "No SD card", g_pl_cur, tw);
}
static void draw_playlist(void){
    const int X = g_ox, Y = PL_Y, W = pl_w();
    // horni lista: roh, dlazdice, titulek uprostred, roh
    spr(S_PLEDIT, 0, 0, 25, 20, X, Y);
    for (int x = 25; x < W - 25; x += 25) spr(S_PLEDIT, 127, 0, 25, 20, X + x, Y);
    spr(S_PLEDIT, 26, 0, 100, 20, X + (W - 100) / 2, Y);
    spr(S_PLEDIT, 153, 0, 25, 20, X + W - 25, Y);
    // stred: levy a pravy okraj (29 px dlazdice, posledni oriznuta), pozadi seznamu
    int mid = g_th - Y - 20 - 38;                                  // na sirku 66 px, na vysku 146 px
    g_pl_rowh = g_portrait ? 10 : 9;
    g_pl_rows = (mid - 2) / g_pl_rowh;
    for (int y = 0; y < mid; y += 29){ int h = mid - y < 29 ? mid - y : 29;
        spr(S_PLEDIT, 0, 42, 12, h, X, Y + 20 + y); spr(S_PLEDIT, 31, 42, 20, h, X + W - 20, Y + 20 + y); }
    fill(X + 12, Y + 20, W - 32, mid, g_pl_bg);
    if (g_sel < g_top) g_top = g_sel;
    if (g_sel >= g_top + g_pl_rows) g_top = g_sel - g_pl_rows + 1;
    for (int r = 0; r < g_pl_rows && g_top + r < g_ntr; r++)
        if (g_top + r == g_sel) fill(X + 12, Y + 21 + r * g_pl_rowh, W - 32, g_pl_rowh, g_pl_sel);
    pl_texts();
    // posuvnik
    if (g_ntr > g_pl_rows){ int hy = (mid - 18) * g_top / (g_ntr - g_pl_rows); spr(S_PLEDIT, 52, 53, 8, 18, X + W - 15, Y + 20 + hy); }
    else spr(S_PLEDIT, 52, 53, 8, 18, X + W - 15, Y + 20);
    // spodni lista: levy roh (na vysku oriznuty) + pravy roh
    spr(S_PLEDIT, 0, 72, W - 150, 38, X, Y + 20 + mid);
    spr(S_PLEDIT, 126, 72, 150, 38, X + W - 150, Y + 20 + mid);
    // celkovy cas v dolni liste: aktualni / celkem
    if (g_state != ST_STOP){ char b[40]; long s = cur_sec(), T = g_total_sec;
        snprintf(b, sizeof b, "%ld:%02ld/%ld:%02ld", s / 60, s % 60, T / 60, T % 60); txt5(X + W - 141, Y + 20 + mid + 10, b, 18); }
}
// vestaveny jednoduchy vzhled, kdyz neni zadny skin
static void draw_plain(void){
    fill(0, 0, g_tw, g_th, RGB(20, 20, 32));
    text8(8, 4, "WINAMP  (no skin found)", RGB(255, 210, 80), 0);
    text8(8, 16, "put .wsz skins to SD:/winamp/", RGB(150, 150, 170), 0);
    char b[80];
    snprintf(b, sizeof b, "%s %ld:%02ld", g_state == ST_PLAY ? ">" : g_state == ST_PAUSE ? "||" : "[]", cur_sec() / 60, cur_sec() % 60);
    text8(8, 32, b, RGB(0, 255, 0), 0);
    text8(8, 44, g_state != ST_STOP ? g_title : "", RGB(0, 255, 0), g_tw - 16);
    if (g_no_sd) text8(g_tw - 88, 32, "No SD card", RGB(255, 120, 80), 0);
    for (int b2 = 0; b2 < 19; b2++) fill(8 + b2 * 6, 80 - g_bars[b2] * 2, 5, g_bars[b2] * 2, g_vis[2 + 8]);
    if (g_sel < g_top) g_top = g_sel;
    int nr = (g_th - 96) / 10;
    if (g_sel >= g_top + nr) g_top = g_sel - nr + 1;
    for (int r = 0; r < nr && g_top + r < g_ntr; r++){
        int i = g_top + r, y = 96 + r * 10;
        if (i == g_sel) fill(0, y - 1, g_tw, 10, g_pl_sel);
        snprintf(b, sizeof b, "%d. %s", i + 1, g_tr[i].name);
        text8(8, y, b, i == g_cur && g_state != ST_STOP ? g_pl_cur : g_pl_norm, g_tw - 16);
    }
}
static void draw_all(long t){
    if (!g_portrait){
        target(g_back, FB_W, FB_H); g_ox = WX; g_cut = 0;
        fill(0, 0, FB_W, FB_H, g_skin_ok ? g_pl_bg : 0);
        if (g_skin_ok){ draw_main(t); draw_playlist(); } else draw_plain();
    } else if (g_skin_ok){
        target(g_lg, 240, 320); g_ox = 0; g_cut = 1;                   // uzke okno 1:1, bez zmensovani
        draw_main(t); draw_playlist();
        rotate_lg();
    } else {
        target(g_lg, 240, 320); draw_plain(); rotate_lg();
    }
    target(g_back, FB_W, FB_H);
    present();
}

// ======================= vstupy =======================
static int g_kfd = -1, g_tfd = -1;
static int g_tx, g_ty, g_td, g_tp, g_tsx, g_tsy;
static int input_key(void){                        // vraci scancode stisku nebo -1, touch zvlast
    struct input_event ev; int k = -1;
    if (g_kfd >= 0) while (read(g_kfd, &ev, sizeof ev) == sizeof ev) if (ev.type == EV_KEY && ev.value == 1 && k < 0) k = ev.code;
    return k;
}
// dotyk: vraci 1 pri pusteni (klepnuti), souradnice v g_tsx/g_tsy
static int input_touch(void){
    struct input_event ev; int tap = 0;
    if (g_tfd < 0) return 0;
    while (read(g_tfd, &ev, sizeof ev) == sizeof ev){
        if (ev.type == EV_ABS){ if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) g_tx = ev.value; if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) g_ty = ev.value; }
        else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) g_td = ev.value ? 1 : 0;
        else if (ev.type == EV_SYN){
            if (g_td && !g_tp){ g_tsx = g_tx; g_tsy = g_ty; }
            if (!g_td && g_tp) tap = 1;
            g_tp = g_td;
        }
    }
    return tap;
}
static void next_skin(void){
    if (!g_nskin) return;
    for (int n = 0; n < g_nskin; n++){
        g_skin_idx = (g_skin_idx + 1) % g_nskin;
        if (skin_load(g_skins[g_skin_idx]) == 0) return;
    }
}
static void cfg_save(void){
    FILE *f = fopen(CFG_PATH, "w"); if (!f) return;
    fprintf(f, "%d %d %d %d %d\n%s\n", g_volume, g_shuffle, g_repeat, g_sel, g_portrait, g_nskin ? g_skins[g_skin_idx] : "");
    fclose(f);
}
static void cfg_load(char *skin, int sl){
    FILE *f = fopen(CFG_PATH, "r"); skin[0] = 0; if (!f) return;
    char l[600];
    if (fgets(l, sizeof l, f)){
        int pt = 1;
        if (sscanf(l, "%d %d %d %d %d", &g_volume, &g_shuffle, &g_repeat, &g_sel, &pt) < 4){ g_volume = 80; g_sel = 0; }
        g_portrait = pt ? 1 : 0;                                   // stary format bez 5. cisla -> na vysku
    }
    if (g_volume < 0 || g_volume > 100) g_volume = 80;
    if (fgets(l, sizeof l, f)){ l[strcspn(l, "\r\n")] = 0; snprintf(skin, sl, "%s", l); }
    fclose(f);
}
// akce na klepnuti do hlavniho okna / playlistu
#define K_REPEAT 1001                       // virtualni klavesa: repeat (jen dotykem)
static int touch_action(int x, int y){
    if (g_portrait){ int lx0 = y, ly0 = FB_W - 1 - x; x = lx0; y = ly0; }   // fb -> logicke na vysku 240x320
    if (!g_skin_ok){ if (y < 14) return SC_ALPHA; if (y >= 96){ int i = g_top + (y - 96) / 10; if (i < g_ntr){ if (i == g_sel) ui_play(i); g_sel = i; } } return 0; }
    int lx, ly;
    if (g_portrait){ lx = x; ly = y; }                                  // uzke okno: x >= CUT_X je posunute
    else { lx = x - WX; ly = y; }
    if (ly < 14) return SC_ALPHA;                                       // titulek = otocit obraz
    if (g_portrait && ly >= 88 && ly < 106 && lx >= CUT_X && lx < CUT_X + 28) return K_REPEAT;   // repeat (posunuty)
    if (g_portrait && ly >= 70 && ly < 84 && lx >= 16 && lx < 16 + 213 && g_state != ST_STOP){ ui_seek_frac((lx - 16) / 213.0); return 0; }
    if (g_portrait && ly < PL_Y && lx >= CUT_X) lx += CUT_W;           // zbytek hlavniho okna -> puvodni souradnice
    if (ly >= 88 && ly < 106){
        if (lx >= 16 && lx < 39) return SC_4;                       // prev
        if (lx >= 39 && lx < 62) return SC_ENTER;                   // play
        if (lx >= 62 && lx < 85) return SC_5;                       // pause
        if (lx >= 85 && lx < 108) return SC_0;                      // stop
        if (lx >= 108 && lx < 130) return SC_6;                     // next
        if (lx >= 136 && lx < 158) return SC_FUNC;                  // eject = dalsi skin
        if (!g_portrait && lx >= 164 && lx < 211) return SC_YEL;    // shuffle (jen na sirku)
        if (lx >= 210 && lx < 238) return K_REPEAT;                 // repeat
    }
    if (ly >= 70 && ly < 84 && lx >= 16 && lx < 264 && g_state != ST_STOP){ ui_seek_frac((lx - 16) / 248.0); return 0; }
    if (ly >= 55 && ly < 72 && lx >= 105 && lx < 177){ g_volume = (lx - 107) * 100 / 68; if (g_volume < 0) g_volume = 0; if (g_volume > 100) g_volume = 100; return 0; }
    if (ly >= PL_Y + 20 && ly < PL_Y + 20 + g_pl_rows * g_pl_rowh && lx >= 12 && lx < pl_w() - 20){
        int i = g_top + (ly - PL_Y - 21) / g_pl_rowh;
        if (i >= 0 && i < g_ntr){ if (i == g_sel) ui_play(i); g_sel = i; }
    }
    return 0;
}

// ======================= hlavni smycka =======================
#ifdef WA_HOST
int wa_host_hook(long frame);                     // host test: snimky / konec
#endif
static void wa_main(void){
    setenv("TZ", "UTC0", 1); tzset();
    srand(time(NULL));
#ifndef WA_HOST
    freopen(LOG_PATH, "w", stdout); setvbuf(stdout, NULL, _IOLBF, 0); dup2(fileno(stdout), 2);
    signal(SIGSEGV, on_crash); signal(SIGBUS, on_crash); signal(SIGILL, on_crash); signal(SIGFPE, on_crash); signal(SIGABRT, on_crash);
#endif
#ifdef WA_HOST
    static uint16_t hostfb[FB_W * FB_H]; g_fb = hostfb;
#else
    int fd = open("/dev/fb", O_RDWR);
    if (fd >= 0){ g_fb = mmap(0, FB_W * FB_H * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (g_fb == MAP_FAILED) g_fb = NULL; }
    if (!g_fb) return;
    g_kfd = open("/dev/keypad", O_RDONLY | O_NONBLOCK);
    g_tfd = open("/dev/tp", O_RDONLY | O_NONBLOCK);
#endif
    printf("[WINAMP] start\n"); FL();
    skin_defaults();
    fill(0, 0, FB_W, FB_H, 0); text8(16, 80, "Winamp - loading...", RGB(255, 210, 80), 0); present();
    // SD kartu nepripojujeme sami (pripoji ji menu patch) - jen zjistime, jestli je
    int sd = sd_mounted();
    step(sd ? "SD card: mounted" : "SD card: not mounted (mount it in the patch menu)");
    step("scanning MAINAPP/rockbox, MAINAPP/mp3...");
    radio_load();
    scan_dir(APP_DIR "/rockbox", 0); scan_dir(APP_DIR "/mp3", 0);
    { char b[64]; snprintf(b, sizeof b, "  %d tracks", g_ntr); step(b); }
    if (sd){
        step("scanning SD:/mp3 ...");
        { DIR *t = opendir(SD_DIR "/mp3"); if (t){ closedir(t); scan_dir(SD_DIR "/mp3", 0); } else scan_dir(SD_DIR "/MP3", 0); }   // FAT: mp3 == MP3
        { char b[64]; snprintf(b, sizeof b, "  %d tracks", g_ntr); step(b); }
    }
    g_no_sd = !sd;
    step("sorting playlist...");
    qsort(g_tr + g_nradio, g_ntr - g_nradio, sizeof(track_t), tr_cmp);   // stanice zustanou nahore
    step("starting audio...");
    if (audio_start() != 0) printf("[WINAMP] fork failed\n");
    step("looking for skins...");
    if (sd){ scan_skins(SD_DIR "/winamp"); scan_skins(SD_DIR "/WINAMP"); }
    scan_skins(APP_DIR "/lib/so"); scan_skins(APP_DIR "/winamp");     // skiny vedle winamp.so (lib/so) nebo ve winamp/
#ifdef WA_HOST
    { const char *e = getenv("WA_SKINDIR"); if (e) scan_skins(e); const char *m = getenv("WA_MP3DIR"); if (m){ scan_dir(m, 0); qsort(g_tr + g_nradio, g_ntr - g_nradio, sizeof(track_t), tr_cmp); } }
#endif
    printf("[WINAMP] %d tracks, %d skins\n", g_ntr, g_nskin); FL();
    { char b[64]; snprintf(b, sizeof b, "  %d skins, loading skin...", g_nskin); step(b); }
    char want[600]; cfg_load(want, sizeof want);
    if (g_sel >= g_ntr) g_sel = 0;
    int loaded = 0;
    for (int i = 0; i < g_nskin && !loaded; i++) if (!strcmp(g_skins[i], want)){ g_skin_idx = i; loaded = skin_load(want) == 0; }
    // bez ulozene volby: vychozi originalni Winamp skin (base-2.91), jinak prvni pouzitelny
    for (int i = 0; i < g_nskin && !loaded; i++) if (strstr(g_skins[i], "base-2.91")){ g_skin_idx = i; loaded = skin_load(g_skins[i]) == 0; }
    if (!loaded && g_nskin){ g_skin_idx = g_nskin - 1; next_skin(); }
    step("running");

    long last_draw = 0, frame = 0, btn_t = 0;
    for (;;){
        long t = now_ms();
        int k = input_key();
        if (input_touch()) k = touch_action(g_tsx, g_tsy) ?: k;
#ifdef WA_HOST
        { int hk = wa_host_hook(frame); if (hk == -2) break; if (hk > 0) k = hk; }
#endif
        if (k == SC_ESC) break;
        int bd = -1;
        switch (k){
            case SC_ENTER: ui_play(g_sel); bd = 1; break;
            case SC_5: ui_pause(); bd = 2; break;
            case SC_0: ui_stop(); bd = 3; break;
            // 4: po 3 s znovu od zacatku skladby, u radia vzdy predchozi stanice
            case SC_4: { int n = g_state != ST_STOP && cur_sec() > 3 && g_cur >= g_nradio ? g_cur : pick_next(-1); if (n >= 0){ g_sel = n; if (g_state != ST_STOP) ui_play(n); } bd = 0; break; }
            case SC_6: { int n = pick_next(1); if (n >= 0){ g_sel = n; if (g_state != ST_STOP) ui_play(n); } bd = 4; break; }
            case SC_2: if (g_sel > 0) g_sel--; break;
            case SC_8: if (g_sel < g_ntr - 1) g_sel++; break;
            case SC_1: g_volume = g_volume >= 5 ? g_volume - 5 : 0; break;
            case SC_3: g_volume = g_volume <= 95 ? g_volume + 5 : 100; break;
            case SC_7: ui_seek_rel(-10); break;
            case SC_9: ui_seek_rel(10); break;
            case SC_YEL: g_shuffle = !g_shuffle; break;
            case SC_ALPHA: g_portrait = !g_portrait; memset(g_back, 0, sizeof g_back); break;   // na vysku / na sirku
            case K_REPEAT: g_repeat = !g_repeat; break;
            case SC_FUNC: next_skin(); bd = 5; break;
        }
        if (bd >= 0){ g_btn_down = bd; btn_t = t; }
        if (g_btn_down >= 0 && t - btn_t > 150) g_btn_down = -1;
        if (k > 0) cfg_save();

        if (ui_sync()){                                                // skladba dohrala -> dalsi
            int n = pick_next(1); if (n >= 0){ g_sel = n; ui_play(n); } else ui_stop();
        }
        usleep(15000);
        if (t - last_draw >= 70){
            if (g_state == ST_PLAY) fft_bars();
            else for (int b = 0; b < 19; b++){ if (g_bars[b]) g_bars[b]--; if (g_peaks[b]) g_peaks[b]--; }
            draw_all(t); last_draw = t;
        }
        frame++;
    }
    cfg_save();
    if (g_child > 0){ cmd(C_QUIT, 0); waitpid(g_child, NULL, 0); }
    skin_free();
    if (g_kfd >= 0) close(g_kfd);
    if (g_tfd >= 0) close(g_tfd);
    printf("[WINAMP] exit\n"); FL();
}
#ifndef WA_HOST
void _init(void){ wa_main(); }
#else
void wa_host_main(void){ wa_main(); }
#endif
