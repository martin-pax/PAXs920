// videotest.c - VideoTEST v0.2 pro PAX S920 (hodiny: stranka 4, klavesa 8 -> lib/so/videotest.so)
// Hriste pro video: MPEG1 (pl_mpeg, zatim jen obraz) ze souboru nebo ze serveru ok1kpi.cz:
//   CT1..CT5  - zive vysilani (HLS, segmenty MPEG-TS 320x180 25 fps), Basic auth z videotest.cfg
//   ESPFLIX   - filmy media/<slug>/video.ts (MPEG-TS 352x192), stahovani po kouscich pres Range
//   soubory   - /data/app/MAINAPP/video/*.mpg (MPEG-PS) a *.ts
// Stahuje proces na pozadi (fork) do /tmp/vt/cNNNNNN.ts, prehravac je cte popořadě a maze.
//
// Konfigurace /data/app/MAINAPP/videotest.cfg (radky):
//   auth jmeno:heslo                     (pro CT, neni-li PAX na povolene IP)
//   base https://ok1kpi.cz/~ok1vhb/      (nepovinne)
//
// Menu:     2 / 8 nahoru / dolu, 4 / 6 o stranku, 5 / ENTER pustit, dotyk na radek pustit, cervene X konec
// Prehravani: 4 / 6 predchozi / dalsi, 5 pauza, 0 rezim 25 fps / MAX, cervene X zpet do menu, dotyk pauza
//
// Selftest: /data/app/MAINAPP/videotest.flag obsahuje "<cislo polozky> <sekundy>" -> /tmp/videotest.log
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <poll.h>
#include <signal.h>
#include <time.h>
#include <sys/time.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <linux/input.h>
#ifdef __arm__
#include <ucontext.h>
#endif

#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"
#include "../font8x8_basic.h"
#include "vt_audio.h"

#define VT_VERSION "v0.8"
#define FB_W 320
#define FB_H 240
#define VIDEO_DIR "/data/app/MAINAPP/video"
#define CFG_PATH  "/data/app/MAINAPP/videotest.cfg"
#define FLAG_PATH "/data/app/MAINAPP/videotest.flag"
#define LOG_PATH  "/tmp/videotest.log"
#define QDIR      "/tmp/vt"

// HTTPS klient (textCZ/https_get.c)
int web_get(const char *url, const char *outfile, char *err, int errlen);
extern const char *web_extra_hdr;
extern int web_status;
extern long web_range_total;
extern char web_dns_log[];
void web_dns_fallback(const char *host, const char *ip);
extern void (*web_trace)(const char *step);

static inline void FL(void){ fflush(stdout); }
// POZOR: long je na PAXu 32 bitu -> mikrosekundy jako long long, cas od startu programu
static time_t g_t0;
static long long now_us(void){ struct timeval tv; gettimeofday(&tv, NULL); if (!g_t0) g_t0 = tv.tv_sec - 1; return (long long)(tv.tv_sec - g_t0) * 1000000LL + tv.tv_usec; }
static long now_ms(void){ return (long)(now_us() / 1000); }

static uint16_t *g_fb;
#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
#define C_CYAN  RGB(120, 200, 255)
#define C_GREEN RGB(80, 255, 120)
#define C_YEL   RGB(255, 220, 0)
#define C_RED   RGB(255, 80, 80)
#define C_GREY  RGB(140, 140, 150)
#define C_SEL   RGB(30, 60, 130)

// ---------------- text 8x8 ----------------
static void text(const char *s, int x, int y, uint16_t c, uint16_t bg){
    for (; *s; s++, x += 8){
        unsigned ch = (unsigned char)*s; if (ch < 32 || ch > 127) ch = '?';
        const uint8_t *g = font8x8_basic[ch - 32];
        for (int yy = 0; yy < 8; yy++) for (int xx = 0; xx < 8; xx++){
            int X = x + xx, Y = y + yy;
            if ((unsigned)X < FB_W && (unsigned)Y < FB_H) g_fb[Y * FB_W + X] = (g[yy] >> xx) & 1 ? c : bg;
        }
    }
}
static void fill(int x0, int y0, int w, int h, uint16_t c){
    for (int y = y0; y < y0 + h && y < FB_H; y++) for (int x = x0; x < x0 + w && x < FB_W; x++) if (x >= 0 && y >= 0) g_fb[y * FB_W + x] = c;
}
static void clear(uint16_t c){ fill(0, 0, FB_W, FB_H, c); }

// ---------------- YCbCr 4:2:0 -> RGB565 (cele cislo), meritko na sirku 320 ----------------
static int16_t t_rv[256], t_gu[256], t_gv[256], t_bu[256];
static uint8_t clamp_t[1024], *clamp = clamp_t + 384;
static void yuv_init(void){
    for (int i = 0; i < 256; i++){
        int c = i - 128;
        t_rv[i] = (int16_t)((91881 * c) >> 16);
        t_gu[i] = (int16_t)((22554 * c) >> 16);
        t_gv[i] = (int16_t)((46802 * c) >> 16);
        t_bu[i] = (int16_t)((116130 * c) >> 16);
    }
    for (int i = -384; i < 640; i++) clamp[i] = i < 0 ? 0 : i > 255 ? 255 : i;
}
static int g_xmap[FB_W], g_ow, g_oh, g_ox, g_oy, g_lw, g_lh;
static void layout(int w, int h){
    g_lw = w; g_lh = h;
    g_ow = FB_W; g_oh = h * FB_W / w;
    if (g_oh > FB_H){ g_oh = FB_H; g_ow = w * FB_H / h; }
    g_ox = (FB_W - g_ow) / 2; g_oy = (FB_H - g_oh) / 2;
    for (int x = 0; x < g_ow; x++) g_xmap[x] = x * w / g_ow;
}
static void blit(plm_frame_t *f){
    const int w = f->width;
    if (w != g_lw || (int)f->height != g_lh){ clear(0); layout(w, f->height); }
    for (int oy = 0; oy < g_oh; oy++){
        int sy = oy * (int)f->height / g_oh;
        const uint8_t *Y = f->y.data + sy * f->y.width;
        const uint8_t *Cb = f->cb.data + (sy >> 1) * f->cb.width;
        const uint8_t *Cr = f->cr.data + (sy >> 1) * f->cr.width;
        uint16_t *d = g_fb + (g_oy + oy) * FB_W + g_ox;
        if (g_ow == w){
            for (int x = 0; x < w; x += 2){
                int cb = Cb[x >> 1], cr = Cr[x >> 1];
                int rv = t_rv[cr], g = t_gu[cb] + t_gv[cr], bu = t_bu[cb];
                int y0 = Y[x], y1 = Y[x + 1];
                d[x]     = (uint16_t)(((clamp[y0 + rv] >> 3) << 11) | ((clamp[y0 - g] >> 2) << 5) | (clamp[y0 + bu] >> 3));
                d[x + 1] = (uint16_t)(((clamp[y1 + rv] >> 3) << 11) | ((clamp[y1 - g] >> 2) << 5) | (clamp[y1 + bu] >> 3));
            }
        } else {
            for (int ox = 0; ox < g_ow; ox++){
                int sx = g_xmap[ox], cb = Cb[sx >> 1], cr = Cr[sx >> 1], y = Y[sx];
                d[ox] = (uint16_t)(((clamp[y + t_rv[cr]] >> 3) << 11) | ((clamp[y - t_gu[cb] - t_gv[cr]] >> 2) << 5) | (clamp[y + t_bu[cb]] >> 3));
            }
        }
    }
}

// ---------------- vstup ----------------
#define MAX_IN 8
static int g_in[MAX_IN], g_nin, g_td, g_tx, g_ty, g_tap_x, g_tap_y;
enum { K_NONE, K_UP, K_DOWN, K_PREV, K_NEXT, K_OK, K_MODE, K_EXIT, T_TAP, K_VDN, K_VUP };
static void input_open(void){
    const char *p[] = { "/dev/keypad", "/dev/tp" };
    for (int i = 0; i < 2; i++){ int fd = open(p[i], O_RDONLY | O_NONBLOCK); if (fd >= 0) g_in[g_nin++] = fd; }
}
static int key_map(int c){
    switch (c){
        case 3: case KEY_UP: return K_UP;                // 2
        case 9: case KEY_DOWN: return K_DOWN;            // 8
        case 5: case KEY_LEFT: return K_PREV;            // 4
        case 7: case KEY_RIGHT: return K_NEXT;           // 6
        case 6: case 28: case KEY_SPACE: return K_OK;    // 5 / ENTER
        case 11: return K_MODE;                          // 0
        case 2: return K_VDN;                            // 1 = tiseji
        case 4: return K_VUP;                            // 3 = hlasiteji
        case 223: case KEY_ESC: return K_EXIT;           // cervene X
    }
    return K_NONE;
}
static int input_poll(int ms){
    struct pollfd pf[MAX_IN];
    for (int i = 0; i < g_nin; i++){ pf[i].fd = g_in[i]; pf[i].events = POLLIN; pf[i].revents = 0; }
    if (!g_nin){ if (ms > 0) usleep(ms * 1000); return K_NONE; }
    if (poll(pf, g_nin, ms < 0 ? 0 : ms) <= 0) return K_NONE;
    int res = K_NONE;
    for (int i = 0; i < g_nin; i++){
        if (!(pf[i].revents & POLLIN)) continue;
        struct input_event ev;
        while (read(pf[i].fd, &ev, sizeof ev) == sizeof ev){
            int m = K_NONE;
            if (ev.type == EV_ABS){ if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) g_tx = ev.value; if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) g_ty = ev.value; continue; }
            if (ev.type == EV_KEY && ev.code == BTN_TOUCH){ if (!ev.value && g_td){ m = T_TAP; g_tap_x = g_tx; g_tap_y = g_ty; } g_td = ev.value; }
            else if (ev.type == EV_KEY && ev.value == 1) m = key_map(ev.code);
            if (m != K_NONE && res == K_NONE) res = m;
        }
    }
    return res;
}

// ---------------- polozky ----------------
enum { IT_CT, IT_FLIX, IT_FILE, IT_NET };
typedef struct { int type; char name[40]; char arg[256]; } item_t;
#define MAXI 96
static item_t g_it[MAXI]; static int g_ni;
static char g_base[160] = "https://ok1kpi.cz/~ok1vhb/";
static char g_auth_hdr[200];
static const char *CT_NAMES[5] = { "CT1", "CT2", "CT3 sport", "CT4 CT24", "CT5 art" };
static const char *FLIX[][2] = {
    { "sintel", "Sintel" }, { "copying", "Copying Is Not Theft" }, { "sita", "Sita Sings the Blues" },
    { "egyptians", "Egyptians" }, { "spring", "Spring" }, { "dweebs", "Dweebs" }, { "charade", "Charade" },
    { "livingdead", "Night of the Living Dead" }, { "horrorexpress", "Horror Express" }, { "decay", "Decay" },
    { "ownboy", "Sita: Your Own Boy" }, { "getlamp", "Get Lamp" }, { "nothingtohide", "Nothing to Hide" }, { "punk", "Punk" },
};
static void add_item(int type, const char *name, const char *arg){
    if (g_ni >= MAXI) return;
    g_it[g_ni].type = type;
    snprintf(g_it[g_ni].name, sizeof g_it[0].name, "%s", name);
    snprintf(g_it[g_ni].arg, sizeof g_it[0].arg, "%s", arg);
    g_ni++;
}
static int cmpstr(const void *a, const void *b){ return strcmp(a, b); }
static void build_items(void){
    add_item(IT_NET, "NET test (DNS + HTTPS)", "");
    for (int i = 0; i < 5; i++){ char a[8]; snprintf(a, sizeof a, "ct%d", i + 1); add_item(IT_CT, CT_NAMES[i], a); }
    for (unsigned i = 0; i < sizeof FLIX / sizeof FLIX[0]; i++) add_item(IT_FLIX, FLIX[i][1], FLIX[i][0]);
    char files[32][256]; int nf = 0;
    DIR *d = opendir(VIDEO_DIR);
    if (d){
        struct dirent *e;
        while ((e = readdir(d)) && nf < 32){
            const char *x = strrchr(e->d_name, '.');
            if (x && (!strcasecmp(x, ".mpg") || !strcasecmp(x, ".mpeg") || !strcasecmp(x, ".ts"))) snprintf(files[nf++], 256, "%s", e->d_name);
        }
        closedir(d);
    }
    qsort(files, nf, 256, cmpstr);
    for (int i = 0; i < nf; i++){ char p[300]; snprintf(p, sizeof p, "%s/%s", VIDEO_DIR, files[i]); add_item(IT_FILE, files[i], p); }
}

static void b64(const char *in, char *out){
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int n = strlen(in), o = 0;
    for (int i = 0; i < n; i += 3){
        unsigned v = (unsigned char)in[i] << 16 | (i + 1 < n ? (unsigned char)in[i + 1] << 8 : 0) | (i + 2 < n ? (unsigned char)in[i + 2] : 0);
        out[o++] = T[v >> 18 & 63]; out[o++] = T[v >> 12 & 63];
        out[o++] = i + 1 < n ? T[v >> 6 & 63] : '='; out[o++] = i + 2 < n ? T[v & 63] : '=';
    }
    out[o] = 0;
}
static void cfg_load(void){
    FILE *f = fopen(CFG_PATH, "r"); if (!f) return;
    char l[256];
    while (fgets(l, sizeof l, f)){
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "auth ", 5)){ char e[200]; b64(l + 5, e); snprintf(g_auth_hdr, sizeof g_auth_hdr, "Authorization: Basic %s\r\n", e); }
        else if (!strncmp(l, "base ", 5)) snprintf(g_base, sizeof g_base, "%s", l + 5);
        else if (!strncmp(l, "dns ", 4)){ char h[64], ip[32]; if (sscanf(l + 4, "%63s %31s", h, ip) == 2) web_dns_fallback(h, ip); }
    }
    fclose(f);
}

// ---------------- fronta kousku v /tmp/vt ----------------
static void q_clear(void){
    mkdir(QDIR, 0777);
    DIR *d = opendir(QDIR); if (!d) return;
    struct dirent *e; char p[300];
    while ((e = readdir(d))) if (e->d_name[0] != '.'){ snprintf(p, sizeof p, "%s/%s", QDIR, e->d_name); unlink(p); }
    closedir(d);
}
static int q_count(void){
    DIR *d = opendir(QDIR); if (!d) return 0;
    struct dirent *e; int n = 0;
    while ((e = readdir(d))){ const char *x = strrchr(e->d_name, '.'); if (e->d_name[0] == 'c' && x && !strcmp(x, ".ts")) n++; }
    closedir(d);
    return n;
}
static void st_write(const char *fmt, ...){
    char b[96]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    FILE *f = fopen(QDIR "/status.tmp", "w"); if (!f) return;
    fputs(b, f); fclose(f); rename(QDIR "/status.tmp", QDIR "/status.txt");
}
static void st_read(char *out, int n){
    out[0] = 0; FILE *f = fopen(QDIR "/status.txt", "r"); if (!f) return;
    if (!fgets(out, n, f)) out[0] = 0; fclose(f); out[strcspn(out, "\r\n")] = 0;
}
// POZOR: stat() stara glibc v PAXu neexportuje (je to jen inline obal __xstat) -> "symbol lookup error", exit 127
static long file_size(const char *p){ FILE *f = fopen(p, "rb"); if (!f) return -1; fseek(f, 0, SEEK_END); long n = ftell(f); fclose(f); return n; }

// ---------------- stahovani (proces na pozadi) ----------------
static int g_seq;                                   // poradi kousku
static long g_kbps;
static void child_room(int max){
    while (q_count() >= max){ if (getppid() == 1) _exit(0); usleep(200000); }
    if (getppid() == 1) _exit(0);
}
static void net_log(const char *fmt, ...){
    FILE *f = fopen(LOG_PATH, "a"); if (!f) return;
    time_t t = time(NULL); struct tm *tm = localtime(&t);
    fprintf(f, "%02d:%02d:%02d ", tm ? tm->tm_hour : 0, tm ? tm->tm_min : 0, tm ? tm->tm_sec : 0);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap); fputc('\n', f); fclose(f);
}
// ---------------- ladeni: kde jsme a zachyceni padu ----------------
static volatile const char *g_where = "start";
static volatile pid_t g_child_pid_for_log = -1;
#define WHERE(x) (g_where = (x))
static void on_crash(int sig, siginfo_t *si, void *ucv){
    char b[200]; int n;
#ifdef __arm__
    ucontext_t *u = ucv;
    n = snprintf(b, sizeof b, "CRASH sig %d addr %p pc %lx lr %lx where=%s pid %d (on_crash=%p)\n", sig, si->si_addr,
        (unsigned long)u->uc_mcontext.arm_pc, (unsigned long)u->uc_mcontext.arm_lr, (const char *)g_where, getpid(), (void *)on_crash);
#else
    (void)ucv; n = snprintf(b, sizeof b, "CRASH sig %d addr %p where=%s pid %d\n", sig, si->si_addr, (const char *)g_where, getpid());
#endif
    int fd = open(LOG_PATH, O_WRONLY | O_APPEND | O_CREAT, 0666); if (fd >= 0){ write(fd, b, n); close(fd); }
    _exit(1);
}
static void on_term(int sig){
    char b[96]; int n = snprintf(b, sizeof b, "SIGNAL %d where=%s pid %d\n", sig, (const char *)g_where, getpid());
    int fd = open(LOG_PATH, O_WRONLY | O_APPEND | O_CREAT, 0666); if (fd >= 0){ write(fd, b, n); close(fd); }
    signal(sig, SIG_DFL); raise(sig);
}
static void on_chld(int sig){
    (void)sig; int st; pid_t p;
    while ((p = waitpid(-1, &st, WNOHANG)) > 0){
        char b[96]; int n = snprintf(b, sizeof b, "child %d skoncil: %s %d\n", (int)p, WIFSIGNALED(st) ? "signal" : "exit", WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
        int fd = open(LOG_PATH, O_WRONLY | O_APPEND | O_CREAT, 0666); if (fd >= 0){ write(fd, b, n); close(fd); }
        if (p == g_child_pid_for_log) g_child_pid_for_log = -1;
    }
}
static void trace_step(const char *x){ net_log("  http %s", x); }
static void crash_install(void){
    signal(SIGTERM, on_term); signal(SIGHUP, on_term); signal(SIGINT, on_term); signal(SIGQUIT, on_term);
    signal(SIGUSR1, on_term); signal(SIGUSR2, on_term); signal(SIGALRM, on_term);
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_crash; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGILL, &sa, NULL); sigaction(SIGFPE, &sa, NULL); sigaction(SIGABRT, &sa, NULL);
}
static int child_get(const char *url, const char *hdr, const char *out, char *err){
    web_extra_hdr = hdr;
    long t0 = now_ms();
    int r = web_get(url, out, err, 80);
    if (r) net_log("NET %s -> %s (HTTP %d) dns[%s]", url, err, web_status, web_dns_log);
    else net_log("net ok %s %ld B %ld ms", strrchr(url, '/'), file_size(out), now_ms() - t0);
    long dt = now_ms() - t0, sz = r ? 0 : file_size(out);
    if (!r && dt > 0 && sz > 20000) g_kbps = sz * 8 / dt;
    return r;
}
static void child_commit(const char *part){
    char p[64]; snprintf(p, sizeof p, QDIR "/c%06d.ts", g_seq++);
    rename(part, p);
}
// ESPFLIX: video.ts po kouscich (Range)
#define FLIX_CHUNK (384 * 1024)
static void dl_flix(const char *slug){
    char url[300], hdr[300], err[96]; long off = 0, total = -1; int fails = 0;
    snprintf(url, sizeof url, "%smedia/%s/video.ts", g_base, slug);
    for (;;){
        child_room(6);
        snprintf(hdr, sizeof hdr, "Range: bytes=%ld-%ld\r\n", off, off + FLIX_CHUNK - 1);
        if (child_get(url, hdr, QDIR "/part", err)){
            if (web_status == 416){ break; }
            st_write("chyba: %s", err); if (++fails > 20) break; sleep(1); continue;
        }
        fails = 0;
        if (web_range_total > 0) total = web_range_total;
        long sz = file_size(QDIR "/part"); if (sz <= 0){ sleep(1); continue; }
        off += sz;
        child_commit(QDIR "/part");
        st_write("%ld kbit/s %3ld%%", g_kbps, total > 0 ? off * 100 / total : 0);
        if (web_status == 200 || (total > 0 && off >= total)) break;   // server poslal cely soubor / konec
    }
    FILE *f = fopen(QDIR "/end", "w"); if (f) fclose(f);
}
// CT: want.txt kazdych 10 s, live.m3u8, nove segmenty popořadě
#define CT_START 15                                   // kolik poslednich segmentu vzit na zacatku (30 s, jako CT.html)
#define CT_PREFILL 5                                  // po vypadku pockat na 5 segmentu (10 s)
static void dl_ct(const char *ch){
    char base[256], url[320], err[96], ts[16];
    snprintf(base, sizeof base, "%sct/%s/", g_base, ch);
    long last_want = -1000000; long long last = -1;
    for (;;){
        if (getppid() == 1) _exit(0);
        if (now_ms() - last_want >= 10000){
            snprintf(url, sizeof url, "%swant.txt?%ld", base, (long)time(NULL));
            if (child_get(url, g_auth_hdr, QDIR "/want", err)) st_write("want: %s", err);
            last_want = now_ms();
        }
        snprintf(url, sizeof url, "%slive.m3u8?%ld", base, (long)time(NULL));
        if (child_get(url, g_auth_hdr, QDIR "/m3u8", err)){
            st_write(web_status == 404 ? "kanal se zapina..." : web_status == 401 ? "401: chybi heslo (videotest.cfg)" : "m3u8: %s", err);
            sleep(1); continue;
        }
        long long seqs[64]; int n = 0;
        FILE *f = fopen(QDIR "/m3u8", "r");
        if (f){ char l[256]; while (fgets(l, sizeof l, f) && n < 64) if (l[0] == 's' && strstr(l, ".ts")) seqs[n++] = atoll(l + 1); fclose(f); }
        if (!n){ sleep(1); continue; }
        if (last >= 0 && seqs[n - 1] < last - 50) last = -1;          // kanal se restartoval
        int i0 = 0;
        if (last < 0){ i0 = n > CT_START ? n - CT_START : 0; }
        for (int i = i0; i < n; i++){
            if (seqs[i] <= last) continue;
            child_room(20);
            snprintf(url, sizeof url, "%ss%lld.ts", base, seqs[i]);
            if (child_get(url, g_auth_hdr, QDIR "/part", err)){ st_write("seg: %s", err); break; }
            child_commit(QDIR "/part");
            last = seqs[i];
            st_write("%ld kbit/s  seg %lld", g_kbps, last % 100000);
            if (now_ms() - last_want >= 10000) break;                  // want.txt ma prednost
        }
        snprintf(ts, sizeof ts, "%d", 0); (void)ts;
        sleep(1);
    }
}
static pid_t g_child = -1;
static void dl_start(const item_t *it){
    q_clear(); g_seq = 0;
    pid_t p = fork();
    if (p == 0){
        WHERE("child");
        signal(SIGCHLD, SIG_DFL);
        web_trace = trace_step;
        net_log("child start pid %d", getpid());
        for (int i = 0; i < g_nin; i++) close(g_in[i]);
        if (it->type == IT_FLIX) dl_flix(it->arg); else dl_ct(it->arg);
        _exit(0);
    }
    g_child = p; g_child_pid_for_log = p;
    net_log("fork -> %d", (int)p);
}
static void dl_stop(void){
    if (g_child > 0){ kill(g_child, SIGKILL); usleep(100000); waitpid(g_child, NULL, WNOHANG); g_child = -1; }
    q_clear();
}

// ---------------- MPEG-TS -> MPEG1 video ES ----------------
#define VPID 0x100
static long long g_vpts0 = -1;                       // PTS prvniho video PES (us)
static long long pes_pts(const uint8_t *pl, int len){
    if (len < 14 || !(pl[7] & 0x80)) return -1;
    const uint8_t *q = pl + 9;
    long long p = ((long long)((q[0] >> 1) & 7) << 30) | ((long long)q[1] << 22) | ((long long)(q[2] >> 1) << 15) | ((long long)q[3] << 7) | (q[4] >> 1);
    return p * 1000 / 90;
}
// MPEG-TS: video PID 0x100 -> pl_mpeg, zvuk 0x101 (MP2, CT) / 0x102 (SBC, ESPFLIX) -> vt_audio
static void ts_feed(plm_buffer_t *b, const uint8_t *d, long n){
    long i = 0;
    while (i + 188 <= n){
        if (d[i] != 0x47){ i++; continue; }
        const uint8_t *p = d + i; i += 188;
        int pid = ((p[1] & 0x1F) << 8) | p[2];
        if ((pid != VPID && pid != 0x101 && pid != 0x102) || !(p[3] & 0x10)) continue;
        int pusi = p[1] & 0x40, off = 4;
        if (p[3] & 0x20) off += 1 + p[4];
        if (off >= 188) continue;
        const uint8_t *pl = p + off; int len = 188 - off; long long pts = -1;
        if (pusi && len >= 9 && pl[0] == 0 && pl[1] == 0 && pl[2] == 1){
            pts = pes_pts(pl, len);
            int h = 9 + pl[8]; if (h > len) continue; pl += h; len -= h;
        }
        if (pid == VPID){ if (pts >= 0 && g_vpts0 < 0) g_vpts0 = pts; plm_buffer_write(b, (uint8_t *)pl, len); }
        else {
            if (au_type() == AU_NONE) au_reset(pid == 0x101 ? AU_MP2 : AU_SBC);
            au_feed(pl, len, pts);
        }
    }
}
// zdroj kousku: fronta /tmp/vt nebo mistni .ts soubor
typedef struct { int stream; FILE *f; int qi; int ended; } src_t;
static int src_next(src_t *s, plm_buffer_t *b){       // 1 = pridano, 0 = zatim nic, -1 = konec
    static uint8_t *buf; if (!buf) buf = malloc(FLIX_CHUNK + 4096);
    if (!buf) return -1;
    if (!s->stream){
        long n = fread(buf, 1, 256 * 1024 / 188 * 188, s->f);
        if (n <= 0){ plm_buffer_signal_end(b); return -1; }
        ts_feed(b, buf, n); return 1;
    }
    char p[64]; snprintf(p, sizeof p, QDIR "/c%06d.ts", s->qi);
    long sz = file_size(p);
    if (sz < 0){ if (!access(QDIR "/end", F_OK) && file_size(p) < 0){ plm_buffer_signal_end(b); return -1; } return 0; }
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    long off = 0;
    WHERE("src_next feed");
    for (;;){                                          // kousek muze byt vetsi nez buf - cist po castech
        long n = fread(buf, 1, (FLIX_CHUNK + 4096) / 188 * 188, f);
        if (n <= 0) break;
        ts_feed(b, buf, n); off += n;
    }
    fclose(f); unlink(p); s->qi++;
    net_log("chunk %d: %ld B -> ES buffer %ld B", s->qi - 1, off, (long)plm_buffer_get_remaining(b));
    return 1;
}

// ---------------- prehravani ----------------
static int g_fast = 0;
static FILE *g_log;
static int g_test_sec = 0;                           // selftest: hrat N sekund
static int play_plm_file(const item_t *it);
static void bar_top(const char *name, const char *st){
    if (g_oy < 10) return;
    char b[44]; snprintf(b, sizeof b, "%-18.18s %s", name, st);
    fill(0, 0, FB_W, 10, 0); text(b, 2, 1, C_CYAN, 0);
}
static int play_stream(const item_t *it){
    src_t s = { 0 };
    g_vpts0 = -1; au_reset(AU_NONE);
    if (it->type == IT_FILE){ s.f = fopen(it->arg, "rb"); if (!s.f) return K_NEXT; }
    else { s.stream = 1; dl_start(it); }
    WHERE("plm create");
    plm_buffer_t *b = plm_buffer_create_with_capacity(512 * 1024);
    plm_video_t *v = plm_video_create_with_buffer(b, TRUE);
    plm_video_set_no_delay(v, 1);                     // CT i ESPFLIX: jen I a P snimky
    clear(0); layout(320, 180);
    long long frame_us = 40000, t_stat = now_us(), t_start = t_stat, dec_sum = 0, total_dec = 0;
    long long vbase = -1, ftime = 0, wall_anchor = -1;
    int frames = 0, total = 0, shown = 0, skipped = 0, paused = 0, ret = K_NEXT, k = K_NONE, waiting = 1, stalls = 0, kf = 0;
    plm_frame_t *f = NULL;
    char info[48] = "", st[64] = "";
    long t_st = 0;
    for (;;){
        if (k == K_NONE) k = input_poll(0);
        if (k == K_EXIT || k == K_PREV || k == K_NEXT){ ret = k; break; }
        if (k == K_OK || k == T_TAP) paused = !paused;
        if (k == K_MODE) g_fast = !g_fast;
        if (k == K_VDN || k == K_VUP){
            au_volume += k == K_VUP ? 10 : -10; if (au_volume < 0) au_volume = 0; if (au_volume > 100) au_volume = 100;
            char vb[24]; snprintf(vb, sizeof vb, "hlasitost %d%%", au_volume); bar_top(it->name, vb); t_st = now_ms() + 1500;
        }
        k = K_NONE;
        if (g_test_sec && now_us() - t_start > g_test_sec * 1000000LL){ ret = K_EXIT; break; }
        if (s.stream && now_ms() - t_st > 500){ st_read(st, sizeof st); t_st = now_ms(); }
        if (paused){ bar_top(it->name, "PAUZA"); k = input_poll(50); wall_anchor = -1; continue; }

        if (waiting && s.stream && it->type == IT_CT && access(QDIR "/end", F_OK) && q_count() < CT_PREFILL){
            char w[48]; snprintf(w, sizeof w, "zasoba %d/%d segmentu", q_count(), CT_PREFILL);
            bar_top(it->name, st);
            if (g_oy >= 10){ fill(0, FB_H - 10, FB_W, 10, 0); text(w, 2, FB_H - 9, C_YEL, 0); }
            au_pump();
            k = input_poll(100); continue;
        }
        while (plm_buffer_get_remaining(b) < 160 * 1024 && au_es_len() < 256 * 1024){ int r = src_next(&s, b); if (r <= 0){ if (r < 0) s.ended = 1; break; } }
        WHERE("audio"); au_pump();

        if (!f){
            long long t0 = now_us();
            WHERE("decode");
            f = plm_video_decode(v);
            WHERE("play loop");
            if (!f){
                if (s.ended && au_queued_ms() == 0){ ret = K_NEXT; break; }
                if (s.ended){ k = input_poll(50); continue; }      // dohrat zvuk
                if (!waiting){ waiting = 1; stalls++; }
                char w[48]; snprintf(w, sizeof w, "nacitam... %d", s.stream ? q_count() : 0);
                bar_top(it->name, st[0] ? st : w);
                if (g_oy >= 10){ fill(0, FB_H - 10, FB_W, 10, 0); text(w, 2, FB_H - 9, C_YEL, 0); }
                k = input_poll(100); wall_anchor = -1; continue;
            }
            dec_sum += now_us() - t0; total_dec += now_us() - t0; frames++; total++;
            if (waiting){
                if (!total || vbase < 0) net_log("frame %dx%d zvuk %s (%d Hz, dsp %s)", f->width, f->height,
                    au_type() == AU_MP2 ? "MP2" : au_type() == AU_SBC ? "SBC" : "zadny", au_hz(), au_dsp_ok() ? "ok" : "NE");
                waiting = 0;
                double fr = plm_video_get_framerate(v); if (fr > 1) frame_us = (long long)(1000000.0 / fr);
            }
            if (vbase < 0){ vbase = g_vpts0 >= 0 ? g_vpts0 : 0; kf = 0; }
            ftime = vbase + (long long)kf * frame_us; kf++;
        }
        // kdy snimek ukazat: hodiny = zvuk (co prave zni), jinak hodiny ve zdi
        long long clk = au_clock_us();
        if (clk < 0){
            if (wall_anchor < 0) wall_anchor = now_us() - ftime;
            clk = now_us() - wall_anchor;
        } else wall_anchor = -1;
        if (!g_fast){
            long long d = ftime - clk;
            if (d > 3000000 || d < -2000000){ vbase = clk - (long long)(kf - 1) * frame_us; d = 0; }   // skok PTS (restart kanalu)
            if (d > 2000){ int ms = (int)(d / 1000); k = input_poll(ms > 15 ? 15 : ms); continue; }   // jeste ne
            if (d < -150000){ f = NULL; skipped++; continue; }                                      // pozde - zahodit, dohnat
        }
        WHERE("blit");
        blit(f); f = NULL; shown++;
        long long t2 = now_us();
        if (t2 - t_stat >= 1000000){
            double fps = shown * 1e6 / (t2 - t_stat);
            snprintf(info, sizeof info, "%4.1f fps dek %2ld ms A%3lld q%d %s", fps, frames ? (long)(dec_sum / frames / 1000) : 0L,
                     au_queued_ms(), s.stream ? q_count() : 0, g_fast ? "MAX" : "");
            printf("[VT] %s | %s\n", info, st); FL();
            if (g_log){ fprintf(g_log, "%s skip %d | %s\n", info, skipped, st); fflush(g_log); }
            frames = 0; shown = 0; dec_sum = 0; t_stat = t2;
        }
        if (g_oy >= 10){ if (now_ms() > t_st - 1000) bar_top(it->name, st); fill(0, FB_H - 10, FB_W, 10, 0); text(info, 2, FB_H - 9, C_GREEN, 0); }
    }
    if (g_log && total) fprintf(g_log, "%s: %d snimku, dekodovani %ld ms/snimek, vypadku %d, zahozeno %d\n", it->name, total, (long)(total_dec / total / 1000), stalls, skipped);
    au_close();
    plm_video_destroy(v);
    if (s.f) fclose(s.f);
    if (s.stream) dl_stop();
    net_log("play konec ret %d snimku %d", ret, total);
    return ret;
}
// MPEG-PS soubor (.mpg) pres plm_t
static int play_plm_file(const item_t *it){
    plm_t *plm = plm_create_with_filename(it->arg);
    if (!plm) return K_NEXT;
    plm_set_audio_enabled(plm, 0);
    long long frame_us = (long long)(1000000.0 / (plm_get_framerate(plm) > 1 ? plm_get_framerate(plm) : 25));
    clear(0); layout(plm_get_width(plm), plm_get_height(plm));
    long long t_next = now_us(), t_stat = t_next, dec_sum = 0;
    int frames = 0, paused = 0, ret = K_NEXT, k = K_NONE; char info[48] = "";
    for (;;){
        if (k == K_NONE) k = input_poll(0);
        if (k == K_EXIT || k == K_PREV || k == K_NEXT){ ret = k; break; }
        if (k == K_OK || k == T_TAP) paused = !paused;
        if (k == K_MODE){ g_fast = !g_fast; t_next = now_us(); }
        k = K_NONE;
        if (paused){ bar_top(it->name, "PAUZA"); k = input_poll(50); t_next = now_us(); continue; }
        long long t0 = now_us();
        plm_frame_t *f = plm_decode_video(plm);
        if (!f) break;
        long long t1 = now_us(); blit(f); long long t2 = now_us();
        dec_sum += t1 - t0; frames++;
        if (t2 - t_stat >= 1000000){ snprintf(info, sizeof info, "%4.1f fps dek %2ld ms %s", frames * 1e6 / (t2 - t_stat), (long)(dec_sum / frames / 1000), g_fast ? "MAX" : ""); frames = 0; dec_sum = 0; t_stat = t2; }
        if (g_oy >= 10){ bar_top(it->name, ""); fill(0, FB_H - 10, FB_W, 10, 0); text(info, 2, FB_H - 9, C_GREEN, 0); }
        if (!g_fast){ t_next += frame_us; long long w = t_next - now_us(); if (w > 0) k = input_poll((int)(w / 1000)); else if (w < -200000) t_next = now_us(); }
    }
    plm_destroy(plm);
    return ret;
}
static int net_test(void){
    char l[8][64]; int n = 0, k;
    const char *urls[3]; char u0[256], u1[256];
    snprintf(u0, sizeof u0, "%s", g_base);
    snprintf(u1, sizeof u1, "%sct/live.m3u8", g_base);
    urls[0] = u0; urls[1] = u1; urls[2] = "https://opendata.adsb.fi/api/v3/lat/50/lon/14/dist/1";
    clear(0); text("NET test ...", 4, 4, C_CYAN, 0);
    FILE *rf = fopen("/etc/resolv.conf", "r");
    if (rf){ char b[128]; int y = 0; while (fgets(b, sizeof b, rf) && y < 2) if (!strncmp(b, "nameserver", 10)){ b[strcspn(b, "\r\n")] = 0; snprintf(l[n++], 64, "%.40s", b); y++; } fclose(rf); }
    for (int i = 0; i < 3 && n < 8; i++){
        char err[96]; web_extra_hdr = i == 1 ? g_auth_hdr : NULL;
        long t0 = now_ms(); int r = web_get(urls[i], "/tmp/vt_nettest", err, sizeof err); long dt = now_ms() - t0;
        const char *h = strstr(urls[i], "//"); h = h ? h + 2 : urls[i];
        int ok = !r || (i == 1 && web_status == 404);           // CT: 404 = heslo prijato (soubor schvalne neexistuje)
        snprintf(l[n++], 64, "%.18s %s %d %ldms", h, ok ? "OK" : i == 1 && web_status == 401 ? "HESLO?" : "CHYBA", web_status, dt);
        if (!ok && n < 8) snprintf(l[n++], 64, " %.36s", err);
        if (n < 8) snprintf(l[n++], 64, " dns %.34s", web_dns_log);
        net_log("NETTEST %s r=%d HTTP %d %s dns[%s] %ld ms", urls[i], r, web_status, r ? err : "", web_dns_log, dt);
        clear(0); text("NET test ...", 4, 4, C_CYAN, 0);
        for (int j = 0; j < n; j++) text(l[j], 4, 24 + j * 14, 0xFFFF, 0);
    }
    unlink("/tmp/vt_nettest");
    text("ok1kpi.cz/ct 404 = heslo prijato", 4, FB_H - 30, C_GREY, 0);
    text("libovolna klavesa = zpet", 4, FB_H - 14, C_YEL, 0);
    while ((k = input_poll(1000)) == K_NONE) if (g_test_sec) break;
    return K_EXIT;
}
static int play(int i){
    const item_t *it = &g_it[i];
    if (it->type == IT_NET) return net_test();
    printf("[VT] play %s (%s)\n", it->name, it->arg); FL();
    if (g_log){ fprintf(g_log, "play %s\n", it->name); fflush(g_log); }
    const char *x = strrchr(it->arg, '.');
    if (it->type == IT_FILE && x && strcasecmp(x, ".ts")) return play_plm_file(it);
    return play_stream(it);
}

// ---------------- menu ----------------
#define ROWS 17
#define ROW_H 12
#define LIST_Y 22
static void draw_menu(int sel, int top){
    clear(0);
    fill(0, 0, FB_W, 14, RGB(20, 30, 60));
    text("VideoTEST " VT_VERSION, 4, 3, C_CYAN, RGB(20, 30, 60));
    text("ok1kpi.cz", FB_W - 9 * 8 - 4, 3, C_GREY, RGB(20, 30, 60));
    for (int r = 0; r < ROWS && top + r < g_ni; r++){
        int i = top + r, y = LIST_Y + r * ROW_H;
        uint16_t bg = i == sel ? C_SEL : 0;
        if (i == sel) fill(0, y - 2, FB_W, ROW_H, bg);
        const char *tag = g_it[i].type == IT_CT ? "TV  " : g_it[i].type == IT_FLIX ? "FLIX" : g_it[i].type == IT_NET ? "NET " : "FILE";
        uint16_t tc = g_it[i].type == IT_CT ? C_RED : g_it[i].type == IT_FLIX ? C_YEL : C_GREEN;
        text(tag, 4, y, tc, bg);
        text(g_it[i].name, 44, y, 0xFFFF, bg);
    }
    if (top > 0) text("^", FB_W - 12, LIST_Y, C_GREY, 0);
    if (top + ROWS < g_ni) text("v", FB_W - 12, LIST_Y + (ROWS - 1) * ROW_H, C_GREY, 0);
    if (!g_auth_hdr[0]) text("CT: chybi auth ve videotest.cfg", 4, FB_H - 10, C_RED, 0);
}

#ifndef VT_HOSTTEST
void _init(void)
{
    int fd = open("/dev/fb", O_RDWR);
    if (fd >= 0){ g_fb = mmap(0, FB_W * FB_H * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (g_fb == MAP_FAILED) g_fb = NULL; }
    if (!g_fb) return;
    signal(SIGPIPE, SIG_IGN);
    crash_install();
    signal(SIGCHLD, on_chld);
    setenv("TZ", "UTC0", 1); tzset();
    printf("[VT] start " VT_VERSION "\n"); FL();
    web_dns_fallback("ok1kpi.cz", "195.113.101.206");          // kdyz DNS v PAXu selze
    yuv_init(); input_open(); cfg_load(); build_items();
    g_log = fopen(LOG_PATH, "w"); if (g_log) fclose(g_log);
    g_log = fopen(LOG_PATH, "a");                               // "a" - zapisuje sem i stahovaci proces
    if (g_log) setvbuf(g_log, NULL, _IOLBF, 0);
    FILE *fl = fopen(FLAG_PATH, "r");
    if (fl){
        int idx = 0, sec = 30; if (fscanf(fl, "%d %d", &idx, &sec) < 1) idx = 0; fclose(fl); unlink(FLAG_PATH);
        if (idx < 0 || idx >= g_ni) idx = 0;
        g_test_sec = sec;
        play(idx);
        if (g_log) fprintf(g_log, "VIDEOTEST: done\n");
    } else {
        int sel = 0, top = 0;
        for (;;){
            if (sel < top) top = sel;
            if (sel >= top + ROWS) top = sel - ROWS + 1;
            draw_menu(sel, top);
            int k = input_poll(1000);
            if (k == K_EXIT) break;
            if (k == K_UP && sel > 0) sel--;
            if (k == K_DOWN && sel < g_ni - 1) sel++;
            if (k == K_PREV){ sel -= ROWS; if (sel < 0) sel = 0; }
            if (k == K_NEXT){ sel += ROWS; if (sel > g_ni - 1) sel = g_ni - 1; }
            if (k == T_TAP){
                if (g_tap_y < LIST_Y - 4){ sel -= ROWS; if (sel < 0) sel = 0; continue; }
                int r = (g_tap_y - LIST_Y + 2) / ROW_H;
                if (r >= ROWS){ sel += ROWS; if (sel > g_ni - 1) sel = g_ni - 1; continue; }
                if (top + r < g_ni){ sel = top + r; k = K_OK; }
            }
            if (k == K_OK){
                int i = sel;
                for (;;){
                    int r = play(i);
                    if (r == K_EXIT) break;
                    int t = g_it[i].type, j = i;
                    do { j = r == K_PREV ? (j + g_ni - 1) % g_ni : (j + 1) % g_ni; } while (g_it[j].type != t && j != i);
                    i = j; sel = i;
                }
            }
        }
    }
    if (g_log) fclose(g_log);
    for (int i = 0; i < g_nin; i++) close(g_in[i]);
    printf("[VT] konec\n"); FL();
}
int main(void){ _init(); return 0; }
#else
// host test: prehraje mistni .ts/.mpg do fb, nebo pres sit (curl misto web_get v vt_hosttest.c)
void vt_main(uint16_t *fb, const char *what, int sec){
    g_fb = fb; yuv_init(); build_items(); g_log = stdout;
    if (getenv("VT_AUTH")){ char e[200]; b64(getenv("VT_AUTH"), e); snprintf(g_auth_hdr, sizeof g_auth_hdr, "Authorization: Basic %s\r\n", e); } g_test_sec = sec; g_fast = 0;
    item_t it = { IT_FILE, "", "" };
    if (!strncmp(what, "ct", 2)) { it.type = IT_CT; snprintf(it.name, 40, "%s", what); snprintf(it.arg, 256, "%s", what); }
    else if (!strncmp(what, "flix:", 5)) { it.type = IT_FLIX; snprintf(it.name, 40, "%s", what + 5); snprintf(it.arg, 256, "%s", what + 5); }
    else { snprintf(it.name, 40, "%s", what); snprintf(it.arg, 256, "%s", what); }
    g_ni = 1; g_it[0] = it;
    play(0);
}
#endif
