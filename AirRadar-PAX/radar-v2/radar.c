// radar.c - RADAR letadel + meteo pro PAX S920 (hodiny: stranka 4, klavesa 7 -> lib/so/radar.so)
// Inspirace: ESP32 Plane Radar (MatixYo) a ESP-MeteoRadar. Vse primo pres HTTPS z PAXu.
//
// Data:
//   letadla : https://opendata.adsb.fi/api/v3/lat/<lat>/lon/<lon>/dist/<NM>   (JSON, kazdych 5 s)
//   meteo   : https://opendata.chmi.cz/meteorology/weather/radar/composite/maxz/png/  (CHMU, kazdych 5 min)
//   poloha  : /data/app/MAINAPP/radar.cfg, jinak podle IP (http://ip-api.com/json), jinak Praha
//
// Displej na sirku 320x240: vlevo kruhovy radar (prumer 236), vpravo panel s udaji.
// Letadla se mezi stazenimi plynule posouvaji podle rychlosti a kurzu, za sebou nechavaji stopu.
//
// Ovladani:
//   1 / 3         priblizit / oddalit (10 25 50 100 200 km)       dotyk: svih doleva/doprava
//   4 / 6         predchozi / dalsi letadlo (vyber)                dotyk: tuk na letadlo
//   ALPHA (9)     meteo radar CHMU zap/vyp
//   5 / ENTER     zrusit vyber                                     cervene X = konec
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <poll.h>
#include <sys/time.h>
#include <sys/mman.h>
#include <linux/input.h>

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include "../../textCZ/rssfonts.h"

int web_get(const char *url, const char *outfile, char *err, int errlen);   // textCZ/https_get.c

#define FB_W 320
#define FB_H 240
#define CFG_PATH  "/data/app/MAINAPP/radar.cfg"
#define ADSB_FILE "/tmp/radar_adsb.json"
#define WX_LIST   "/tmp/radar_wx.html"
#define WX_FILE   "/tmp/radar_wx.png"
#define FETCH_MS  5000
#define WX_MS     300000
#define RR_MAX 117                // polomer radaru na sirku (pole overlaye)
#define ROT_PATH "/data/app/MAINAPP/radar.rot"
// orientace: 0 na sirku, 1 na vysku (panel nahore), 2 na sirku obracene, 3 na vysku obracene
// kreslime do logickeho bufferu LW x LH, flush() ho otoci do framebufferu
static int g_rot = 0, LW = 320, LH = 240;
static int CX = 119, CY = 120, RR = 117;     // stred a polomer radaru (logicke souradnice)
static int PH = 0;                           // na vysku: vyska horniho panelu

static inline void FL(void){ fflush(stdout); }
// ms od startu programu: tv_sec * 1000 v 32bit long preteka (znamenko se meni kazdych ~24,8 dne
// -> porovnani s 0 / casovace prestaly fungovat). Od startu zacina na >= 1000 ms.
static long now_ms(void){ static long t0 = 0; struct timeval tv; gettimeofday(&tv, NULL); if (!t0) t0 = (long)tv.tv_sec - 1; return ((long)tv.tv_sec - t0) * 1000L + tv.tv_usec / 1000; }

// ---------------- kresleni ----------------
static uint16_t *g_fb;
static uint16_t g_back[FB_W * FB_H];
#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
#define C_BG     RGB(4, 12, 34)
#define C_RING   RGB(20, 110, 60)
#define C_RING2  RGB(12, 60, 36)
#define C_WHITE  RGB(255, 255, 255)
#define C_GREY   RGB(140, 150, 160)
#define C_DGREY  RGB(60, 66, 80)
#define C_YELLOW RGB(255, 230, 0)
#define C_RED    RGB(255, 60, 50)
#define C_CYAN   RGB(0, 220, 255)
#define C_GREEN  RGB(40, 255, 120)
#define C_MAG    RGB(255, 60, 255)
#define C_TEAL   RGB(0, 170, 170)
#define C_PANEL  RGB(10, 16, 28)

static inline void px(int x, int y, uint16_t c){ if ((unsigned)x < (unsigned)LW && (unsigned)y < (unsigned)LH) g_back[y * LW + x] = c; }
static inline void pxb(int x, int y, uint16_t c, int a){       // a = 0..256
    if ((unsigned)x >= (unsigned)LW || (unsigned)y >= (unsigned)LH) return;
    uint16_t *p = &g_back[y * LW + x], b = *p;
    int r = (((c >> 11) & 31) * a + ((b >> 11) & 31) * (256 - a)) >> 8;
    int g = (((c >> 5) & 63) * a + ((b >> 5) & 63) * (256 - a)) >> 8;
    int bl = ((c & 31) * a + (b & 31) * (256 - a)) >> 8;
    *p = (uint16_t)((r << 11) | (g << 5) | bl);
}
static void fill(int x0, int y0, int w, int h, uint16_t c){ for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) px(x, y, c); }
static void line(int x0, int y0, int x1, int y1, uint16_t c){
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;){ px(x0, y0, c); if (x0 == x1 && y0 == y1) break; int e2 = 2 * e; if (e2 >= dy){ e += dy; x0 += sx; } if (e2 <= dx){ e += dx; y0 += sy; } }
}
static void circle(int cx, int cy, int r, uint16_t c){
    int x = r, y = 0, e = 1 - r;
    while (x >= y){
        px(cx + x, cy + y, c); px(cx + y, cy + x, c); px(cx - y, cy + x, c); px(cx - x, cy + y, c);
        px(cx - x, cy - y, c); px(cx - y, cy - x, c); px(cx + y, cy - x, c); px(cx + x, cy - y, c);
        y++; if (e < 0) e += 2 * y + 1; else { x--; e += 2 * (y - x) + 1; }
    }
}
static void tri_fill(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c){
    int minx = (int)floorf(fminf(x0, fminf(x1, x2))), maxx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
    int miny = (int)floorf(fminf(y0, fminf(y1, y2))), maxy = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    for (int y = miny; y <= maxy; y++) for (int x = minx; x <= maxx; x++){
        float w0 = (x1 - x0) * (y - y0) - (y1 - y0) * (x - x0);
        float w1 = (x2 - x1) * (y - y1) - (y2 - y1) * (x - x1);
        float w2 = (x0 - x2) * (y - y2) - (y0 - y2) * (x - x2);
        if ((w0 >= 0 && w1 >= 0 && w2 >= 0) || (w0 <= 0 && w1 <= 0 && w2 <= 0)) px(x, y, c);
    }
}
static int text_w(const rf_font_t *f, const char *s){ int w = 0; for (; *s; s++) w += f->g[(unsigned char)*s < 32 ? 0 : (unsigned char)*s - 32].w; return w; }
static int text(const rf_font_t *f, const char *s, int x, int y, uint16_t col){
    for (; *s; s++){
        const rf_glyph_t *g = &f->g[(unsigned char)*s < 32 ? 0 : (unsigned char)*s - 32];
        const uint8_t *b = f->bits + g->off; int n = 0;
        for (int yy = 0; yy < f->h; yy++) for (int xx = 0; xx < g->w; xx++, n++){ int a = (b[n >> 2] >> ((n & 3) * 2)) & 3; if (a) pxb(x + xx, y + yy, col, a == 3 ? 256 : a * 85); }
        x += g->w;
    }
    return x;
}
#define F10 (&RF_FONTS[0][0])
#define F12 (&RF_FONTS[0][1])
#define F14 (&RF_FONTS[0][2])

// ---------------- konfigurace ----------------
static const int RANGES[] = { 10, 25, 50, 100, 200 };
#define NRANGES 5
static double g_lat = 50.0755, g_lon = 14.4378;
static char g_place[48] = "Praha";
static int g_range = 2, g_wx = 1;
static void cfg_save(void){
    FILE *f = fopen(CFG_PATH, "w");
    if (f){ fprintf(f, "%.5f %.5f %d %d %s\n", g_lat, g_lon, g_range, g_wx, g_place); fclose(f); }
}
static int cfg_load(void){
    FILE *f = fopen(CFG_PATH, "r"); if (!f) return 0;
    int ok = fscanf(f, "%lf %lf %d %d %47[^\n]", &g_lat, &g_lon, &g_range, &g_wx, g_place) >= 2;
    fclose(f);
    if (g_range < 0 || g_range >= NRANGES) g_range = 2;
    return ok;
}
// poloha podle IP adresy (jen kdyz neni radar.cfg)
static int locate_by_ip(void){
    char err[64];
    if (web_get("http://ip-api.com/json/?fields=status,lat,lon,city", "/tmp/radar_ip.json", err, sizeof err)) return 0;
    FILE *f = fopen("/tmp/radar_ip.json", "r"); if (!f) return 0;
    char b[512]; int n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n > 0 ? n : 0] = 0;
    char *la = strstr(b, "\"lat\":"), *lo = strstr(b, "\"lon\":"), *ci = strstr(b, "\"city\":\"");
    if (!la || !lo) return 0;
    g_lat = atof(la + 6); g_lon = atof(lo + 6);
    if (ci){ ci += 8; int k = 0; while (*ci && *ci != '"' && k < 40) g_place[k++] = *ci++; g_place[k] = 0; }
    printf("[RADAR] poloha podle IP: %.4f %.4f %s\n", g_lat, g_lon, g_place); FL();
    return 1;
}

// ---------------- letadla ----------------
#define MAXAC 400
#define TRAIL 10
typedef struct {
    char hex[8], flight[10], reg[12], type[6], desc[40], squawk[6];
    double lat, lon; float alt, gs, track; int ground, has_pos;
    long t_fix;                                  // cas polohy (ms)
    float tx[TRAIL], ty[TRAIL]; int nt;          // stopa (km od stredu)
    int seen;
} ac_t;
static ac_t g_ac[MAXAC]; static int g_nac;
static long g_fetch_t; static int g_fetch_ok; static char g_status[48] = "";

static const char *jfind(const char *o, const char *oe, const char *key){
    char k[32]; snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = strstr(o, k);
    return (p && p < oe) ? p + strlen(k) : NULL;
}
static void jstr(const char *o, const char *oe, const char *key, char *out, int ol){
    out[0] = 0; const char *p = jfind(o, oe, key); if (!p || *p != '"') return;
    p++; int k = 0; while (p < oe && *p != '"' && k < ol - 1) out[k++] = *p++;
    while (k > 0 && out[k - 1] == ' ') k--;
    out[k] = 0;
}
static int jnum(const char *o, const char *oe, const char *key, double *v){
    const char *p = jfind(o, oe, key); if (!p || !(isdigit((unsigned char)*p) || *p == '-')) return 0;
    *v = atof(p); return 1;
}
static void km_xy(double lat, double lon, float *x, float *y){
    *x = (float)((lon - g_lon) * 111.32 * cos(g_lat * M_PI / 180));
    *y = (float)((lat - g_lat) * 110.57);
}
static int fetch_planes(void){
    char url[160], err[64];
    int nm = (int)(RANGES[g_range] * 1.25 / 1.852) + 2; if (nm > 250) nm = 250;
    snprintf(url, sizeof url, "https://opendata.adsb.fi/api/v3/lat/%.4f/lon/%.4f/dist/%d", g_lat, g_lon, nm);
    if (web_get(url, ADSB_FILE, err, sizeof err)){ snprintf(g_status, sizeof g_status, "chyba: %.36s", err); return 0; }
    FILE *f = fopen(ADSB_FILE, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *j = malloc(n + 1); if (!j){ fclose(f); return 0; }
    if (fread(j, 1, n, f) != (size_t)n){ fclose(f); free(j); return 0; }
    fclose(f); j[n] = 0;
    long t = now_ms();
    for (int i = 0; i < g_nac; i++) g_ac[i].seen = 0;
    const char *p = strstr(j, "\"ac\":[");
    int count = 0;
    if (p) p += 6;
    while (p && *p){
        while (*p && *p != '{' && *p != ']') p++;
        if (*p != '{') break;
        int depth = 0; const char *o = p, *oe = p;
        for (; *oe; oe++){ if (*oe == '{') depth++; else if (*oe == '}'){ if (--depth == 0) break; } }
        if (!*oe) break;
        char hex[8]; jstr(o, oe, "hex", hex, sizeof hex);
        double lat, lon, v;
        if (hex[0] && jnum(o, oe, "lat", &lat) && jnum(o, oe, "lon", &lon)){
            int k; for (k = 0; k < g_nac && strcmp(g_ac[k].hex, hex); k++);
            if (k == g_nac){ if (g_nac >= MAXAC){ p = oe + 1; continue; } memset(&g_ac[k], 0, sizeof g_ac[k]); snprintf(g_ac[k].hex, 8, "%s", hex); g_nac++; }
            ac_t *a = &g_ac[k];
            a->lat = lat; a->lon = lon; a->has_pos = 1; a->seen = 1; a->t_fix = t;
            jstr(o, oe, "flight", a->flight, sizeof a->flight);
            jstr(o, oe, "r", a->reg, sizeof a->reg);
            jstr(o, oe, "t", a->type, sizeof a->type);
            jstr(o, oe, "desc", a->desc, sizeof a->desc);
            jstr(o, oe, "squawk", a->squawk, sizeof a->squawk);
            const char *ab = jfind(o, oe, "alt_baro");
            a->ground = ab && *ab == '"';
            a->alt = (ab && !a->ground) ? (float)atof(ab) : 0;
            a->gs = jnum(o, oe, "gs", &v) ? (float)v : 0;
            a->track = jnum(o, oe, "track", &v) ? (float)v : (jnum(o, oe, "true_heading", &v) ? (float)v : 0);
            float x, y; km_xy(lat, lon, &x, &y);
            if (a->nt == 0 || fabsf(a->tx[a->nt - 1] - x) + fabsf(a->ty[a->nt - 1] - y) > 0.05f * RANGES[g_range] / 10){
                if (a->nt == TRAIL){ memmove(a->tx, a->tx + 1, sizeof(float) * (TRAIL - 1)); memmove(a->ty, a->ty + 1, sizeof(float) * (TRAIL - 1)); a->nt--; }
                a->tx[a->nt] = x; a->ty[a->nt] = y; a->nt++;
            }
            count++;
        }
        p = oe + 1;
    }
    free(j);
    // letadla, ktera zmizela, vyhodit
    int w = 0; for (int i = 0; i < g_nac; i++) if (g_ac[i].seen) g_ac[w++] = g_ac[i];
    g_nac = w;
    snprintf(g_status, sizeof g_status, "%d letadel", g_nac);
    printf("[RADAR] adsb.fi: %d letadel (%ld B)\n", count, n); FL();
    return 1;
}

// ---------------- meteo radar CHMU ----------------
// pacz2gmaps3 (680x460): mapa je vyrez 598x378 od [0,82] (zbytek = zahlavi, bocni prumety, legenda),
// Web Mercator, okraje lat 48.047..51.458, lon 11.267..19.624 (pomer stran sedi: 1.580 vs 598/378 = 1.582)
#define WX_LON0 11.267
#define WX_LON1 19.624
#define WX_LAT0 48.047
#define WX_LAT1 51.458
#define WX_X0 0
#define WX_Y0 82
#define WX_W 598
#define WX_H 378
static unsigned char *g_wx_img; static int g_wx_w, g_wx_h;
static char g_wx_time[16] = "";
static uint16_t g_wx_ov[(2 * RR_MAX + 1) * (2 * RR_MAX + 1)]; static uint8_t g_wx_a[(2 * RR_MAX + 1) * (2 * RR_MAX + 1)];
static int g_wx_ov_range = -1, g_wx_ov_valid = 0, g_wx_ov_rr = -1;
static double merc_y(double lat){ return log(tan(M_PI / 4 + lat * M_PI / 360)); }
static void wx_build_overlay(void){
    g_wx_ov_valid = 0; g_wx_ov_range = g_range; g_wx_ov_rr = RR;
    if (!g_wx_img) return;
    double my0 = merc_y(WX_LAT1), my1 = merc_y(WX_LAT0);         // horni a dolni okraj
    double kx = 111.32 * cos(g_lat * M_PI / 180), rng = RANGES[g_range];
    int any = 0;
    for (int y = -RR; y <= RR; y++) for (int x = -RR; x <= RR; x++){
        int i = (y + RR) * (2 * RR + 1) + (x + RR);
        g_wx_a[i] = 0;
        if (x * x + y * y > RR * RR) continue;
        double lon = g_lon + (x * rng / RR) / kx, lat = g_lat - (y * rng / RR) / 110.57;
        if (lon < WX_LON0 || lon > WX_LON1 || lat < WX_LAT0 || lat > WX_LAT1) continue;
        int ix = WX_X0 + (int)((lon - WX_LON0) / (WX_LON1 - WX_LON0) * WX_W);
        int iy = WX_Y0 + (int)((merc_y(lat) - my0) / (my1 - my0) * WX_H);
        if (ix < 0 || iy < 0 || ix >= g_wx_w || iy >= g_wx_h) continue;
        unsigned char *c = g_wx_img + (iy * g_wx_w + ix) * 4;
        if (c[3] < 40) continue;
        if (abs(c[0] - c[1]) < 24 && abs(c[1] - c[2]) < 24) continue;     // seda/cerna/bila = ramecek, popisky, mimo dosah
        g_wx_ov[i] = RGB(c[0], c[1], c[2]); g_wx_a[i] = 170; any = 1;
    }
    g_wx_ov_valid = any;
}
static int fetch_wx(void){
    char err[64];
    if (web_get("https://opendata.chmi.cz/meteorology/weather/radar/composite/maxz/png/", WX_LIST, err, sizeof err)) return 0;
    FILE *f = fopen(WX_LIST, "r"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long ln = ftell(f); fseek(f, 0, SEEK_SET);      // seznam ma pres 200 kB
    char *b = malloc(ln + 1); if (!b){ fclose(f); return 0; }
    int n = fread(b, 1, ln, f); fclose(f); b[n > 0 ? n : 0] = 0;
    char last[96] = "";                                  // seznam neni serazeny -> nejvetsi jmeno = nejnovejsi
    for (char *p = b; (p = strstr(p, "href=\"pacz2gmaps3.z_max3d.")); p += 6){
        char *e = strchr(p + 6, '"'); if (!e || e - (p + 6) >= (int)sizeof last) continue;
        char nm[96]; memcpy(nm, p + 6, e - (p + 6)); nm[e - (p + 6)] = 0;
        if (strcmp(nm, last) > 0) snprintf(last, sizeof last, "%s", nm);
    }
    free(b);
    if (!last[0]) return 0;
    char url[200]; snprintf(url, sizeof url, "https://opendata.chmi.cz/meteorology/weather/radar/composite/maxz/png/%s", last);
    if (web_get(url, WX_FILE, err, sizeof err)) return 0;
    f = fopen(WX_FILE, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *d = malloc(sz); if (!d){ fclose(f); return 0; }
    if (fread(d, 1, sz, f) != (size_t)sz){ fclose(f); free(d); return 0; }
    fclose(f);
    int w, h, c;
    unsigned char *img = stbi_load_from_memory(d, (int)sz, &w, &h, &c, 4);
    free(d);
    if (!img) return 0;
    if (g_wx_img) stbi_image_free(g_wx_img);
    g_wx_img = img; g_wx_w = w; g_wx_h = h;
    // cas z nazvu: ...YYYYMMDD.HHMM.0.png (UTC)
    char *dt = strstr(last, "max3d."); int mo = 0, dd = 0, hh = 0, mm = 0;
    if (dt && sscanf(dt + 6, "%*4d%2d%2d.%2d%2d", &mo, &dd, &hh, &mm) == 4){
        int off = (mo > 3 && mo < 10) || (mo == 3 && dd >= 25) || (mo == 10 && dd < 25) ? 2 : 1;   // SELC / SEC (priblizne)
        snprintf(g_wx_time, sizeof g_wx_time, "%02d:%02d", (hh + off) % 24, mm);
    }
    printf("[RADAR] meteo %s %dx%d\n", last, w, h); FL();
    wx_build_overlay();
    return 1;
}

// ---------------- letiste a mista ----------------
// Vestavena letiste (kresli se na radaru a lze je vybrat jako stred). Dalsi mista / letiste:
// /data/app/MAINAPP/radar_apt.txt, radek "ICAO lat lon Nazev" (ICAO = 4 znaky, nebo "-" pro misto bez letiste),
// napr.  "LKCS 48.9464 14.4275 Ceske Budejovice"  nebo  "- 49.4 15.6 Jihlava".
typedef struct { char icao[8]; double lat, lon; char name[28]; } apt_t;
static const apt_t APT0[] = {
    {"LKPR",50.1008,14.2600,"Praha Ruzyne"},{"LKKB",50.1214,14.5436,"Praha Kbely"},{"LKVO",50.2166,14.3958,"Vodochody"},
    {"LKTB",49.1513,16.6944,"Brno Turany"},{"LKMT",49.6963,18.1111,"Ostrava Mosnov"},{"LKKV",50.2030,12.9150,"Karlovy Vary"},
    {"LKPD",50.0134,15.7386,"Pardubice"},{"LKCS",48.9464,14.4275,"Ceske Budejovice"},{"LKNA",49.1658,16.1250,"Namest n. O."},
    {"LKCV",49.9397,15.3817,"Caslav"},{"LKKU",49.0294,17.4397,"Kunovice"},{"LKHK",50.2533,15.8453,"Hradec Kralove"},
    {"LKLN",49.6758,13.2747,"Plzen Line"},{"LKMH",50.5400,15.0067,"Mnichovo Hradiste"},{"LKPO",49.4258,17.4047,"Prerov"},
    {"LZIB",48.1702,17.2127,"Bratislava"},{"LZKZ",48.6631,21.2411,"Kosice"},{"LZPP",48.6252,17.8284,"Piestany"},
    {"LZTT",49.0736,20.2411,"Poprad"},{"LZZI",49.2315,18.6135,"Zilina"},{"LZSL",48.6378,19.1342,"Sliac"},
    {"LOWW",48.1103,16.5697,"Viden"},{"LOWL",48.2332,14.1875,"Linec"},{"LOWS",47.7933,13.0043,"Salcburk"},
    {"LOWG",46.9911,15.4396,"Graz"},{"LOWI",47.2602,11.3439,"Innsbruck"},
    {"EDDM",48.3538,11.7861,"Mnichov"},{"EDDN",49.4987,11.0780,"Norimberk"},{"EDDP",51.4239,12.2364,"Lipsko"},
    {"EDDC",51.1328,13.7672,"Drazdany"},{"EDDB",52.3667,13.5033,"Berlin"},{"EDDF",50.0333,8.5706,"Frankfurt"},
    {"EDQD",49.9843,11.6384,"Bayreuth"},{"EDMO",48.0814,11.2831,"Oberpfaffenhofen"},
    {"EPWR",51.1027,16.8858,"Wroclaw"},{"EPKT",50.4743,19.0800,"Katowice"},{"EPKK",50.0777,19.7848,"Krakow"},
    {"EPWA",52.1657,20.9671,"Varsava"},{"EPPO",52.4211,16.8263,"Poznan"},{"EPRZ",50.1100,22.0190,"Rzeszow"},
    {"LHBP",47.4369,19.2556,"Budapest"},{"LHDC",47.4889,21.6153,"Debrecin"},
};
#define MAXAPT 160
static apt_t APT[MAXAPT]; static int NAPT;
static void apt_load(void){
    NAPT = 0;
    for (unsigned i = 0; i < sizeof APT0 / sizeof APT0[0] && NAPT < MAXAPT; i++) APT[NAPT++] = APT0[i];
    FILE *f = fopen("/data/app/MAINAPP/radar_apt.txt", "r"); if (!f) return;
    char l[160];
    while (fgets(l, sizeof l, f) && NAPT < MAXAPT){
        apt_t a; memset(&a, 0, sizeof a); int n = 0;
        if (l[0] == '#' || sscanf(l, "%7s %lf %lf %n", a.icao, &a.lat, &a.lon, &n) < 3) continue;
        snprintf(a.name, sizeof a.name, "%s", l + n); a.name[strcspn(a.name, "\r\n")] = 0;
        if (!a.name[0]) snprintf(a.name, sizeof a.name, "%s", a.icao);
        APT[NAPT++] = a;
    }
    fclose(f);
}

// ---------------- vykresleni ----------------
static int g_sel = -1;                                    // vybrane letadlo (index)
static char g_sel_hex[8] = "";
static uint16_t alt_color(float ft, int ground){
    if (ground) return C_GREY;
    if (ft < 3000) return RGB(255, 200, 0);
    if (ft < 10000) return RGB(160, 255, 0);
    if (ft < 20000) return RGB(0, 255, 160);
    if (ft < 30000) return RGB(0, 200, 255);
    return RGB(200, 140, 255);
}
// aktualni poloha letadla v px (odhad z rychlosti a kurzu od posledniho stazeni)
static int ac_pos(const ac_t *a, long t, float *sx, float *sy, float *kx, float *ky){
    float x, y; km_xy(a->lat, a->lon, &x, &y);
    float dt = (t - a->t_fix) / 1000.0f; if (dt > 30) dt = 30;
    float v = a->gs * 1.852f / 3600.0f;                    // km/s
    x += sinf(a->track * (float)M_PI / 180) * v * dt;
    y += cosf(a->track * (float)M_PI / 180) * v * dt;
    if (kx){ *kx = x; *ky = y; }
    float s = RR / (float)RANGES[g_range];
    *sx = CX + x * s; *sy = CY - y * s;
    return 1;
}
static void draw_radar(long t){
    for (int i = 0; i < FB_W * FB_H; i++) g_back[i] = 0;
    // pozadi kruhu + meteo
    if (g_wx && (g_wx_ov_range != g_range || g_wx_ov_rr != RR)) wx_build_overlay();
    for (int y = -RR; y <= RR; y++) for (int x = -RR; x <= RR; x++){
        if (x * x + y * y > RR * RR) continue;
        int i = (y + RR) * (2 * RR + 1) + (x + RR);
        g_back[(CY + y) * LW + CX + x] = C_BG;
        if (g_wx && g_wx_ov_valid && g_wx_a[i]) pxb(CX + x, CY + y, g_wx_ov[i], g_wx_a[i]);
    }
    // otaceny paprsek (sonar) se stopou
    float ang = (t % 4000) / 4000.0f * 2 * (float)M_PI;
    for (int k = 0; k < 24; k++){
        float a = ang - k * 0.02f;
        int a8 = 90 - k * 3; if (a8 < 8) a8 = 8;
        for (int r = 4; r < RR; r += 1) pxb(CX + (int)(sinf(a) * r), CY - (int)(cosf(a) * r), C_GREEN, a8);
    }
    // krouzky + kriz
    for (int k = 1; k <= 4; k++) circle(CX, CY, RR * k / 4, k == 4 ? C_RING : C_RING2);
    line(CX - RR, CY, CX + RR, CY, C_RING2); line(CX, CY - RR, CX, CY + RR, C_RING2);
    text(F10, "N", CX - 3, CY - RR + 1, C_WHITE); text(F10, "S", CX - 3, CY + RR - 12, C_WHITE);
    text(F10, "W", CX - RR + 2, CY - 6, C_WHITE); text(F10, "E", CX + RR - 9, CY - 6, C_WHITE);
    char b[48];
    for (int k = 1; k <= 3; k++){
        float km = RANGES[g_range] * k / 4.0f;
        snprintf(b, sizeof b, km < 10 ? "%.1f" : "%.0f", km);
        text(F10, b, CX + RR * k / 4 + 2, CY + 1, C_RING);
    }
    // letiste
    float s = RR / (float)RANGES[g_range];
    for (int i = 0; i < NAPT; i++){
        float x, y; km_xy(APT[i].lat, APT[i].lon, &x, &y);
        float sx = CX + x * s, sy = CY - y * s;
        if ((sx - CX) * (sx - CX) + (sy - CY) * (sy - CY) > (RR - 6) * (RR - 6)) continue;
        fill((int)sx - 2, (int)sy - 2, 5, 5, C_TEAL);
        if (RANGES[g_range] <= 100 && APT[i].icao[0] != '-') text(F10, APT[i].icao, (int)sx + 4, (int)sy - 5, C_TEAL);
    }
    fill(CX - 1, CY - 1, 3, 3, C_WHITE);                   // stred = moje poloha
    // letadla
    g_sel = -1;
    for (int i = 0; i < g_nac; i++){
        ac_t *a = &g_ac[i];
        if (g_sel_hex[0] && !strcmp(a->hex, g_sel_hex)) g_sel = i;
        if (a->ground) continue;
        float sx, sy; ac_pos(a, t, &sx, &sy, NULL, NULL);
        float dx = sx - CX, dy = sy - CY, d = sqrtf(dx * dx + dy * dy);
        uint16_t col = alt_color(a->alt, a->ground);
        if (d > RR - 3){                                    // mimo kruh: tecka na okraji ve spravnem smeru
            px(CX + (int)(dx / d * (RR - 2)), CY + (int)(dy / d * (RR - 2)), C_RED);
            px(CX + (int)(dx / d * (RR - 3)), CY + (int)(dy / d * (RR - 3)), C_RED);
            continue;
        }
        for (int k = 0; k < a->nt; k++){                    // stopa
            int tx = CX + (int)(a->tx[k] * s), ty = CY - (int)(a->ty[k] * s);
            pxb(tx, ty, col, 60 + k * 15);
        }
        float tr = a->track * (float)M_PI / 180, sn = sinf(tr), cs = cosf(tr);
        // vektor rychlosti = 1 minuta letu
        float vl = a->gs * 1.852f / 60.0f * s;
        if (vl > 40) vl = 40;
        line((int)sx, (int)sy, (int)(sx + sn * vl), (int)(sy - cs * vl), C_MAG);
        // trojuhelnik ve smeru letu
        float L = 6, W = 3.5f;
        tri_fill(sx + sn * L, sy - cs * L, sx - sn * L * 0.6f + cs * W, sy + cs * L * 0.6f + sn * W,
                 sx - sn * L * 0.6f - cs * W, sy + cs * L * 0.6f - sn * W, col);
        if (i == g_sel){ circle((int)sx, (int)sy, 10, C_YELLOW); circle((int)sx, (int)sy, 11, C_YELLOW); }
        // stitek: volaci znak + letova hladina (doprava od letadla, na vychodni strane doleva)
        snprintf(b, sizeof b, "%s", a->flight[0] ? a->flight : a->hex);
        char b2[16]; snprintf(b2, sizeof b2, "%03d", (int)(a->alt / 100));
        if (RANGES[g_range] >= 100 && i != g_sel) continue;            // velky rozsah: stitek jen u vybraneho
        int lw = text_w(F10, b);
        int lx = dx > 20 ? (int)sx - 8 - lw : (int)sx + 8, ly = (int)sy - 10;
        text(F10, b, lx, ly, i == g_sel ? C_YELLOW : C_WHITE);
        text(F10, b2, lx, ly + 10, col);
    }
}
// panel: sloupec 1 (cas, misto, stav) a sloupec 2 (vybrane letadlo / napoveda);
// na sirku pod sebou vpravo, na vysku nahore vedle sebe ("na dve pulky")
static int g_tx0, g_ty0;                                   // poloha casu (klepnuti = otocit)
static void draw_panel(long t){
    char b[64];
    int c1x, c1y, c2x, c2y, portrait = g_rot & 1;
    if (portrait){
        fill(0, 0, LW, PH, C_PANEL);
        line(LW / 2, 2, LW / 2, PH - 3, C_DGREY);
        c1x = 4; c1y = 1; c2x = LW / 2 + 5; c2y = 2;
    } else {
        int x0 = 2 * RR + 6;
        fill(x0 - 2, 0, LW - x0 + 2, LH, C_PANEL);
        line(x0, 70, LW - 3, 70, C_DGREY);
        c1x = x0; c1y = 1; c2x = x0; c2y = 76;
    }
    time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm);
    snprintf(b, sizeof b, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
    g_tx0 = c1x; g_ty0 = c1y;
    text(F14, b, c1x, c1y, C_CYAN);
    text(F10, g_place, c1x, c1y + 19, C_GREY);
    snprintf(b, sizeof b, "rozsah %d km", RANGES[g_range]); text(F10, b, c1x, c1y + 31, C_WHITE);
    text(F10, g_status, c1x, c1y + 43, g_fetch_ok ? C_GREEN : C_RED);
    if (g_wx) { snprintf(b, sizeof b, "meteo %s", g_wx_img ? g_wx_time : "..."); text(F10, b, c1x, c1y + 55, C_TEAL); }
    else text(F10, "meteo vyp", c1x, c1y + 55, C_DGREY);
    // legenda vysky: na sirku ve sloupci 2, na vysku ve sloupci 1 pod stavem
    int lgx = portrait ? c1x : c2x, lgy = portrait ? c1y + 72 : c2y + 76;
    if (g_sel >= 0){
        ac_t *a = &g_ac[g_sel];
        float sx, sy, kx, ky; ac_pos(a, t, &sx, &sy, &kx, &ky);
        int x0 = c2x, y = c2y - 2;
        text(F14, a->flight[0] ? a->flight : a->hex, x0, y, C_YELLOW); y += 18;
        if (a->reg[0]){ text(F10, a->reg, x0, y, C_WHITE); y += 11; }
        if (a->type[0]){ text(F10, a->type, x0, y, C_WHITE); y += 11; }
        if (a->desc[0]){ char d[24]; snprintf(d, sizeof d, portrait ? "%.19s" : "%.13s", a->desc); text(F10, d, x0, y, C_GREY); y += 11; }
        y += 3;
        snprintf(b, sizeof b, "%d m", (int)(a->alt * 0.3048f)); text(F12, b, x0, y, alt_color(a->alt, a->ground));
        snprintf(b, sizeof b, "FL%03d", (int)(a->alt / 100));
        if (portrait){ text(F10, b, x0 + 62, y + 2, C_GREY); y += 14; } else { y += 14; text(F10, b, x0, y, C_GREY); y += 12; }
        snprintf(b, sizeof b, "%d km/h", (int)(a->gs * 1.852f)); text(F12, b, x0, y, C_WHITE); y += 14;
        snprintf(b, sizeof b, "kurz %d", (int)a->track); text(F10, b, x0, y, C_GREY);
        snprintf(b, sizeof b, "%.1f km", sqrtf(kx * kx + ky * ky));
        if (portrait) text(F10, b, x0 + 56, y, C_GREY); else { y += 11; text(F10, b, x0, y, C_GREY); }
        y += 11;
        if (a->squawk[0]){ snprintf(b, sizeof b, "sq %s", a->squawk); text(F10, b, x0, y, !strcmp(a->squawk, "7700") || !strcmp(a->squawk, "7600") || !strcmp(a->squawk, "7500") ? C_RED : C_GREY); }
        if (!portrait) return;
    } else {
        text(F10, "1/3 rozsah", c2x, c2y, C_GREY);
        text(F10, "4/6 vyber", c2x, c2y + 12, C_GREY);
        text(F10, "ALPHA meteo", c2x, c2y + 24, C_GREY);
        text(F10, "tuk = letadlo", c2x, c2y + 36, C_GREY);
        text(F10, "tuk cas/8 otoc", c2x, c2y + 48, C_GREY);
        text(F10, "7 misto  X konec", c2x, c2y + 60, C_GREY);
    }
    const char *L[5] = { "<1 km", "<3 km", "<6 km", "<9 km", ">9 km" }; float F[5] = { 1000, 5000, 15000, 25000, 35000 };
    if (portrait){                                          // legenda ve 2 sloupcich, at se vejde
        for (int i = 0; i < 5; i++){ int xx = lgx + (i % 2) * 54, yy = lgy + (i / 2) * 12;
            fill(xx, yy + 2, 8, 8, alt_color(F[i], 0)); text(F10, L[i], xx + 11, yy, C_GREY); }
        text(F10, "adsb.fi CHMU", lgx, lgy + 38, C_DGREY);
    } else {
        for (int i = 0; i < 5; i++){ fill(lgx, lgy + 2 + i * 12, 8, 8, alt_color(F[i], 0)); text(F10, L[i], lgx + 12, lgy + i * 12, C_GREY); }
        text(F10, "adsb.fi CHMU", lgx, 226, C_DGREY);
    }
}
static void set_rot(int r){
    g_rot = r & 3;
    if (g_rot & 1){ LW = 240; LH = 320; RR = 94; PH = LH - 2 * RR - 4; CX = 120; CY = PH + 2 + RR; }
    else { LW = 320; LH = 240; RR = 117; PH = 0; CX = 119; CY = 120; }
}
static void rot_save(void){ FILE *f = fopen(ROT_PATH, "w"); if (f){ fprintf(f, "%d\n", g_rot); fclose(f); } }
static void rot_load(void){ FILE *f = fopen(ROT_PATH, "r"); int r = 0; if (f){ if (fscanf(f, "%d", &r) != 1) r = 0; fclose(f); } set_rot(r); }
// logicky buffer -> fyzicky framebuffer 320x240 (rot 1: logicky horni okraj = pravy okraj fb)
static void flush(void){
    if (!g_fb) return;
    if (g_rot == 0){ memcpy(g_fb, g_back, sizeof g_back); return; }
    for (int ly = 0; ly < LH; ly++){
        const uint16_t *src = g_back + ly * LW;
        for (int lx = 0; lx < LW; lx++){
            int fx, fy;
            if (g_rot == 1){ fx = FB_W - 1 - ly; fy = lx; }
            else if (g_rot == 2){ fx = FB_W - 1 - lx; fy = FB_H - 1 - ly; }
            else { fx = ly; fy = FB_H - 1 - lx; }
            g_fb[fy * FB_W + fx] = src[lx];
        }
    }
}
// fyzicky dotyk (fb souradnice) -> logicke
static void touch_log(int fx, int fy, int *lx, int *ly){
    switch (g_rot){
        case 1: *lx = fy; *ly = FB_W - 1 - fx; break;
        case 2: *lx = FB_W - 1 - fx; *ly = FB_H - 1 - fy; break;
        case 3: *lx = FB_H - 1 - fy; *ly = fx; break;
        default: *lx = fx; *ly = fy;
    }
}

// ---------------- vstupy ----------------
enum { K_NONE, K_IN, K_OUT, K_PREV, K_NEXT, K_WX, K_DESEL, K_EXIT, K_ROT, T_TAP, T_SWL, T_SWR, K_LOC, K_UP2, K_DN2 };
#define MAX_IN 10
static int g_in[MAX_IN], g_nin;
static int g_tx, g_ty, g_td, g_tp, g_tsx, g_tsy, g_tlx, g_tly, g_tmv; static long g_tst;
static int g_tap_x, g_tap_y;
static void input_open(void){
    const char *fixed[2] = { "/dev/keypad", "/dev/tp" };
    char seen[2][64] = { "", "" };
    for (int i = 0; i < 2; i++){
        int fd = open(fixed[i], O_RDONLY | O_NONBLOCK); if (fd >= 0) g_in[g_nin++] = fd;
        char t[64]; int n = readlink(fixed[i], t, sizeof t - 1);
        if (n > 0){ t[n] = 0; snprintf(seen[i], 64, "%s%s", t[0] == '/' ? "" : "/dev/", t); }
    }
    for (int n = 0; n < 8 && g_nin < MAX_IN; n++){
        char p[32]; snprintf(p, sizeof p, "/dev/input/event%d", n);
        if (!strcmp(p, seen[0]) || !strcmp(p, seen[1]) || (!seen[0][0] && n < 4)) continue;
        int fd = open(p, O_RDONLY | O_NONBLOCK); if (fd >= 0) g_in[g_nin++] = fd;
    }
}
static int key_map(int c){
    switch (c){
        case 2: case KEY_KPPLUS: case KEY_EQUAL: return K_IN;        // 1
        case 4: case KEY_MINUS: case KEY_KPMINUS: return K_OUT;      // 3
        case 5: case KEY_LEFT: return K_PREV;                       // 4
        case 7: case KEY_RIGHT: return K_NEXT;                      // 6
        case 69: case 10: case KEY_M: return K_WX;                  // ALPHA / 9
        case 9: case KEY_R: return K_ROT;                           // 8 = otocit
        case 8: case KEY_L: return K_LOC;                           // 7 = vyber mista (stred radaru)
        case 6: case 28: case KEY_SPACE: return K_DESEL;            // 5 / ENTER
        case 223: case KEY_ESC: case KEY_Q: return K_EXIT;
    }
    return K_NONE;
}
static int touch_sync(void){
    int r = K_NONE, tx, ty;
    touch_log(g_tx, g_ty, &tx, &ty);                       // dale vse v logickych souradnicich
    if (g_td && !g_tp){ g_tsx = g_tlx = tx; g_tsy = g_tly = ty; g_tst = now_ms(); g_tmv = 0; }
    else if (g_td){ if (abs(tx - g_tsx) > 12 || abs(ty - g_tsy) > 12) g_tmv = 1; g_tlx = tx; g_tly = ty; }
    else if (g_tp){
        int dx = g_tlx - g_tsx, dy = g_tly - g_tsy;
        if (!g_tmv && now_ms() - g_tst < 700){ g_tap_x = g_tsx; g_tap_y = g_tsy; r = T_TAP; }
        else if (abs(dx) > 40 && abs(dx) > 2 * abs(dy)) r = dx < 0 ? T_SWL : T_SWR;
    }
    g_tp = g_td;
    return r;
}
#ifdef RADAR_HOSTTEST
int ht_input(int ms);
#endif
static int input_wait(int ms){
#ifdef RADAR_HOSTTEST
    return ht_input(ms);
#endif
    struct pollfd pf[MAX_IN];
    for (int i = 0; i < g_nin; i++){ pf[i].fd = g_in[i]; pf[i].events = POLLIN; pf[i].revents = 0; }
    if (!g_nin){ usleep(ms * 1000); return K_NONE; }
    if (poll(pf, g_nin, ms) <= 0) return K_NONE;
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
            if (m != K_NONE && res == K_NONE) res = m;
        }
    }
    return res;
}

// vyber letadla: poradi podle vzdalenosti od stredu
static void select_step(int dir, long t){
    int idx[MAXAC], n = 0; float dist[MAXAC];
    for (int i = 0; i < g_nac; i++){
        if (g_ac[i].ground) continue;
        float sx, sy; ac_pos(&g_ac[i], t, &sx, &sy, NULL, NULL);
        float d = (sx - CX) * (sx - CX) + (sy - CY) * (sy - CY);
        if (d > RR * RR) continue;
        int k = n++; while (k > 0 && dist[k - 1] > d){ dist[k] = dist[k - 1]; idx[k] = idx[k - 1]; k--; } dist[k] = d; idx[k] = i;
    }
    if (!n){ g_sel_hex[0] = 0; return; }
    int cur = -1; for (int k = 0; k < n; k++) if (!strcmp(g_ac[idx[k]].hex, g_sel_hex)) cur = k;
    cur = cur < 0 ? (dir > 0 ? 0 : n - 1) : (cur + dir + n) % n;
    snprintf(g_sel_hex, sizeof g_sel_hex, "%s", g_ac[idx[cur]].hex);
}

// ---------------- hlavni smycka ----------------
static void show_msg(const char *a, const char *b);
// ---------------- vyber mista (klavesa 7) ----------------
// 4/6 nahoru/dolu, 1/3 o stranku, 5/ENTER vybrat, X zpet; dotyk na radek = vybrat
static void place_menu(void){
    int n = NAPT + 1;                                   // posledni radek = podle IP
    int sel = 0, rows = (LH - 40) / 16, top = 0;
    for (int i = 0; i < NAPT; i++){ float d = (APT[i].lat - g_lat) * (APT[i].lat - g_lat) + (APT[i].lon - g_lon) * (APT[i].lon - g_lon); if (d < 0.0004f){ sel = i; break; } }
    for (;;){
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        for (int i = 0; i < LW * LH; i++) g_back[i] = C_BG;
        text(F14, "Stred radaru", 6, 4, C_CYAN);
        text(F10, "4/6 vyber  5 OK  X zpet  (radar_apt.txt)", 6, 22, C_GREY);
        for (int r = 0; r < rows && top + r < n; r++){
            int i = top + r, y = 38 + r * 16;
            if (i == sel) fill(0, y - 1, LW, 16, C_DGREY);
            char line[64];
            if (i < NAPT) snprintf(line, sizeof line, "%-4s %s", APT[i].icao[0] == '-' ? "" : APT[i].icao, APT[i].name);
            else snprintf(line, sizeof line, "podle IP adresy (nepresne)");
            text(F12, line, 6, y, i == sel ? C_YELLOW : C_WHITE);
        }
        flush();
        int k = input_wait(1000);
        if (k == K_EXIT || k == K_LOC) return;
        if (k == K_PREV && sel > 0) sel--;
        if (k == K_NEXT && sel < n - 1) sel++;
        if (k == K_IN){ sel -= rows; if (sel < 0) sel = 0; }
        if (k == K_OUT){ sel += rows; if (sel > n - 1) sel = n - 1; }
        if (k == T_TAP){ int r = (g_tap_y - 37) / 16; if (g_tap_y >= 37 && r < rows && top + r < n){ sel = top + r; k = K_DESEL; } }
        if (k == K_DESEL){
            if (sel < NAPT){ g_lat = APT[sel].lat; g_lon = APT[sel].lon; snprintf(g_place, sizeof g_place, "%s", APT[sel].name); }
            else { show_msg("RADAR", "zjistuji polohu..."); locate_by_ip(); }
            cfg_save();
            return;
        }
    }
}
static void show_msg(const char *a, const char *b){
    for (int i = 0; i < FB_W * FB_H; i++) g_back[i] = C_BG;
    text(F14, a, 10, LH / 2 - 20, C_CYAN); if (b) text(F12, b, 10, LH / 2 + 2, C_WHITE);
    flush();
}
static int g_wait_net(void){
    long t0 = now_ms();
    while (now_ms() - t0 < 60000){
        FILE *rf = fopen("/proc/net/route", "r"); int ok = 0;
        if (rf){ char l[160]; while (fgets(l, sizeof l, rf)) if (strstr(l, "\t00000000\t")) ok = 1; fclose(rf); }
        if (ok) return 1;
        char m[32]; snprintf(m, sizeof m, "cekam na Wi-Fi %ld s", (now_ms() - t0) / 1000);
        show_msg("RADAR", m); sleep(1);
    }
    return 0;
}
#ifndef RADAR_HOSTTEST
void _init(void)
#else
void radar_main(void)
#endif
{
    setenv("TZ", "UTC0", 1); tzset();
#ifdef RADAR_HOSTTEST
    static uint16_t hostfb[FB_W * FB_H]; g_fb = hostfb;
#else
    int fd = open("/dev/fb", O_RDWR);
    if (fd >= 0){ g_fb = mmap(0, FB_W * FB_H * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (g_fb == MAP_FAILED) g_fb = NULL; }
    if (!g_fb) return;
#endif
    printf("[RADAR] start\n"); FL();
    int selftest = access("/data/app/MAINAPP/radartest.flag", F_OK) == 0;
    if (selftest) unlink("/data/app/MAINAPP/radartest.flag");
    input_open();
    rot_load();
    apt_load();
    show_msg("RADAR letadel + meteo", "pripojuji se...");
    g_wait_net();
    if (!cfg_load()){ show_msg("RADAR", "zjistuji polohu..."); locate_by_ip(); cfg_save(); }
    long last_fetch = 0, last_wx = 0, frame = 0;
    for (;;){
        long t = now_ms();
        if (t - last_fetch >= FETCH_MS){ g_fetch_ok = fetch_planes(); last_fetch = now_ms(); g_fetch_t = last_fetch; }
        if (g_wx && (!last_wx || t - last_wx >= WX_MS)){ fetch_wx(); last_wx = now_ms(); }
        draw_radar(now_ms());
        draw_panel(now_ms());
        flush();
        frame++;
        if (selftest){
            if (!g_sel_hex[0]) select_step(1, now_ms());
            if (frame == 3){
                FILE *sf = fopen("/tmp/radar_snap.raw", "wb"); if (sf){ fwrite(g_fb, 2, FB_W * FB_H, sf); fclose(sf); }
                FILE *lg = fopen("/tmp/radartest.log", "w");
                if (lg){ fprintf(lg, "poloha %.4f %.4f %s\nletadel %d (%s)\nmeteo %s %dx%d valid %d\nRADARTEST: done\n", g_lat, g_lon, g_place, g_nac, g_status, g_wx_time, g_wx_w, g_wx_h, g_wx_ov_valid); fclose(lg); }
                break;
            }
        }
        int k = input_wait(80);                            // ~10 snimku/s (paprsek, plynuly pohyb)
        switch (k){
            case K_EXIT: goto out;
            case K_IN: case T_SWR: if (g_range > 0){ g_range--; cfg_save(); last_fetch = 0; } break;
            case K_OUT: case T_SWL: if (g_range < NRANGES - 1){ g_range++; cfg_save(); last_fetch = 0; } break;
            case K_NEXT: select_step(1, now_ms()); break;
            case K_PREV: select_step(-1, now_ms()); break;
            case K_DESEL: g_sel_hex[0] = 0; break;
            case K_WX: g_wx = !g_wx; cfg_save(); if (g_wx) last_wx = 0; break;
            case K_ROT: set_rot(g_rot + 1); rot_save(); break;
            case K_LOC: place_menu(); g_sel_hex[0] = 0; last_fetch = 0; break;
            case T_TAP: {
                if (g_tap_x >= g_tx0 - 4 && g_tap_x < g_tx0 + 84 && g_tap_y >= g_ty0 - 4 && g_tap_y < g_ty0 + 22){
                    set_rot(g_rot + 1); rot_save(); break;                          // klepnuti na cas = otocit o 90
                }
                if ((g_rot & 1) ? g_tap_y < PH : g_tap_x > 2 * RR + 4){ g_sel_hex[0] = 0; break; }   // panel = zrusit vyber
                float best = 400; int bi = -1;
                for (int i = 0; i < g_nac; i++){
                    if (g_ac[i].ground) continue;
                    float sx, sy; ac_pos(&g_ac[i], now_ms(), &sx, &sy, NULL, NULL);
                    float d = (sx - g_tap_x) * (sx - g_tap_x) + (sy - g_tap_y) * (sy - g_tap_y);
                    if (d < best){ best = d; bi = i; }
                }
                if (bi >= 0) snprintf(g_sel_hex, sizeof g_sel_hex, "%s", g_ac[bi].hex); else g_sel_hex[0] = 0;
                break;
            }
        }
    }
out:
    for (int i = 0; i < g_nin; i++) close(g_in[i]);
    printf("[RADAR] konec\n"); FL();
}
#ifndef RADAR_HOSTTEST
int main(void){ _init(); return 0; }
#endif
