// videotest.c - VideoTEST pro PAX S920 (hodiny: stranka 4, klavesa 8 -> lib/so/videotest.so)
// Hriste pro video: zatim test dekodovani MPEG1 (pl_mpeg, jen obraz) ze souboru.
// Videa: /data/app/MAINAPP/video/*.mpg  (MPEG1, idealne 320x176 / 320x240, bez B-snimku)
//
// Ovladani:
//   4 / 6      predchozi / dalsi video          5 / ENTER   pauza
//   0          rezim: 25 fps <-> co nejrychleji (benchmark)
//   cervene X  konec                            dotyk       pauza
//
// Selftest: /data/app/MAINAPP/videotest.flag -> prvni video co nejrychleji, log /tmp/videotest.log, konec
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <poll.h>
#include <sys/time.h>
#include <sys/mman.h>
#include <linux/input.h>

#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"
#include "../font8x8_basic.h"

#define FB_W 320
#define FB_H 240
#define VIDEO_DIR "/data/app/MAINAPP/video"
#define FLAG_PATH "/data/app/MAINAPP/videotest.flag"
#define LOG_PATH  "/tmp/videotest.log"

static inline void FL(void){ fflush(stdout); }
static long now_us(void){ struct timeval tv; gettimeofday(&tv, NULL); return tv.tv_sec * 1000000L + tv.tv_usec; }

static uint16_t *g_fb;
#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))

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
static void clear(uint16_t c){ for (int i = 0; i < FB_W * FB_H; i++) g_fb[i] = c; }

// ---------------- YCbCr 4:2:0 -> RGB565 (cele cislo), meritko na sirku 320 ----------------
static int16_t t_rv[256], t_gu[256], t_gv[256], t_bu[256];
static uint8_t clamp_t[1024], *clamp = clamp_t + 384;
static void yuv_init(void){
    for (int i = 0; i < 256; i++){
        int c = i - 128;
        t_rv[i] = (int16_t)((91881 * c) >> 16);          // 1.402
        t_gu[i] = (int16_t)((22554 * c) >> 16);          // 0.344
        t_gv[i] = (int16_t)((46802 * c) >> 16);          // 0.714
        t_bu[i] = (int16_t)((116130 * c) >> 16);         // 1.772
    }
    for (int i = -384; i < 640; i++) clamp[i] = i < 0 ? 0 : i > 255 ? 255 : i;
}
static int g_xmap[FB_W], g_ow, g_oh, g_ox, g_oy;            // vystupni obdelnik
static void layout(int w, int h){
    g_ow = FB_W; g_oh = h * FB_W / w;
    if (g_oh > FB_H){ g_oh = FB_H; g_ow = w * FB_H / h; }
    g_ox = (FB_W - g_ow) / 2; g_oy = (FB_H - g_oh) / 2;
    for (int x = 0; x < g_ow; x++) g_xmap[x] = x * w / g_ow;
}
static void blit(plm_frame_t *f){
    const int w = f->width;
    for (int oy = 0; oy < g_oh; oy++){
        int sy = oy * (int)f->height / g_oh;
        const uint8_t *Y = f->y.data + sy * f->y.width;
        const uint8_t *Cb = f->cb.data + (sy >> 1) * f->cb.width;
        const uint8_t *Cr = f->cr.data + (sy >> 1) * f->cr.width;
        uint16_t *d = g_fb + (g_oy + oy) * FB_W + g_ox;
        if (g_ow == w){                                       // 1:1 sirka - rychla cesta, 2 pixely na chroma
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
static int g_in[MAX_IN], g_nin, g_td;
enum { K_NONE, K_PREV, K_NEXT, K_PAUSE, K_MODE, K_EXIT };
static void input_open(void){
    const char *p[] = { "/dev/keypad", "/dev/tp" };
    for (int i = 0; i < 2; i++){ int fd = open(p[i], O_RDONLY | O_NONBLOCK); if (fd >= 0) g_in[g_nin++] = fd; }
}
static int key_map(int c){
    switch (c){
        case 5: case KEY_LEFT: return K_PREV;            // 4
        case 7: case KEY_RIGHT: return K_NEXT;           // 6
        case 6: case 28: case KEY_SPACE: return K_PAUSE; // 5 / ENTER
        case 11: return K_MODE;                          // 0
        case 223: case KEY_ESC: return K_EXIT;           // cervene X
    }
    return K_NONE;
}
static int input_poll(int ms){
    struct pollfd pf[MAX_IN];
    for (int i = 0; i < g_nin; i++){ pf[i].fd = g_in[i]; pf[i].events = POLLIN; pf[i].revents = 0; }
    if (!g_nin){ if (ms > 0) usleep(ms * 1000); return K_NONE; }
    if (poll(pf, g_nin, ms) <= 0) return K_NONE;
    int res = K_NONE;
    for (int i = 0; i < g_nin; i++){
        if (!(pf[i].revents & POLLIN)) continue;
        struct input_event ev;
        while (read(pf[i].fd, &ev, sizeof ev) == sizeof ev){
            int m = K_NONE;
            if (ev.type == EV_KEY && ev.code == BTN_TOUCH){ if (ev.value && !g_td) m = K_PAUSE; g_td = ev.value; }
            else if (ev.type == EV_KEY && ev.value == 1) m = key_map(ev.code);
            if (m != K_NONE && res == K_NONE) res = m;
        }
    }
    return res;
}

// ---------------- seznam videi ----------------
#define MAXV 64
static char g_files[MAXV][256]; static int g_nf;
static int cmpstr(const void *a, const void *b){ return strcmp(a, b); }
static void scan(void){
    DIR *d = opendir(VIDEO_DIR); if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && g_nf < MAXV){
        const char *x = strrchr(e->d_name, '.');
        if (x && (!strcasecmp(x, ".mpg") || !strcasecmp(x, ".mpeg") || !strcasecmp(x, ".ts")))
            snprintf(g_files[g_nf++], 256, "%s/%s", VIDEO_DIR, e->d_name);
    }
    closedir(d);
    qsort(g_files, g_nf, 256, cmpstr);
}

// ---------------- prehravani jednoho souboru ----------------
// vraci: K_PREV / K_NEXT / K_EXIT
static int g_fast = 0;
static int play(const char *path, int selftest, FILE *lg){
    plm_t *plm = plm_create_with_filename(path);
    if (!plm){ clear(0); text("nelze otevrit:", 4, 100, RGB(255,80,80), 0); text(path, 4, 112, 0xFFFF, 0); sleep(2); return K_NEXT; }
    plm_set_audio_enabled(plm, 0);
    plm_set_loop(plm, 0);
    int w = plm_get_width(plm), h = plm_get_height(plm);
    double fps_src = plm_get_framerate(plm); if (fps_src < 1) fps_src = 25;
    long frame_us = (long)(1000000.0 / fps_src);
    layout(w, h);
    clear(0);
    const char *name = strrchr(path, '/'); name = name ? name + 1 : path;
    printf("[VT] %s %dx%d %.2f fps\n", name, w, h, fps_src); FL();

    long t_next = now_us(), t_stat = t_next, dec_sum = 0, total_dec = 0;
    int frames = 0, total = 0, paused = 0, ret = K_NEXT;
    char info[48] = "";
    int k = K_NONE;
    for (;;){
        if (k == K_NONE) k = input_poll(0);
        if (k == K_EXIT || k == K_PREV || k == K_NEXT){ ret = k; break; }
        if (k == K_PAUSE) paused = !paused;
        if (k == K_MODE){ g_fast = !g_fast; t_next = now_us(); }
        k = K_NONE;
        if (paused){ text("PAUZA", 4, FB_H - 9, RGB(255,220,0), 0); k = input_poll(50); t_next = now_us(); continue; }

        long t0 = now_us();
        plm_frame_t *f = plm_decode_video(plm);
        if (!f){ ret = K_NEXT; break; }                    // konec videa
        long t1 = now_us();
        blit(f);
        long t2 = now_us();
        dec_sum += t1 - t0; total_dec += t1 - t0; frames++; total++;

        if (t2 - t_stat >= 1000000){
            double fps = frames * 1e6 / (t2 - t_stat);
            snprintf(info, sizeof info, "%5.1f fps dek %2ld ms %s", fps, dec_sum / frames / 1000, g_fast ? "MAX" : "25 ");
            printf("[VT] %s\n", info); FL();
            if (lg) fprintf(lg, "%s\n", info);
            frames = 0; dec_sum = 0; t_stat = t2;
        }
        if (g_oy >= 10){                                   // popisky do cernych pruhu
            text(name, 4, 1, RGB(120,200,255), 0);
            text(info, 4, FB_H - 9, RGB(80,255,120), 0);
        }
        if (!g_fast){
            t_next += frame_us;
            long wait = t_next - now_us();
            if (wait > 0) k = input_poll((int)(wait / 1000));
            else if (wait < -200000) t_next = now_us();      // nestiha - neskakat dohanet
        }
    }
    if (lg && total){
        fprintf(lg, "%s %dx%d: %d snimku, prumer dekodovani %ld ms/snimek = %.1f fps max\n",
                name, w, h, total, total_dec / total / 1000, total * 1e6 / (total_dec ? total_dec : 1));
        fflush(lg);
    }
    plm_destroy(plm);
    (void)selftest;
    return ret;
}

#ifndef VT_HOSTTEST
void _init(void)
#else
void vt_main(uint16_t *fb, const char *file)
#endif
{
#ifdef VT_HOSTTEST
    g_fb = fb;
    snprintf(g_files[0], 256, "%s", file); g_nf = 1;
    yuv_init(); g_fast = 1;
    FILE *lg = stdout;
    play(g_files[0], 1, lg);
    return;
#else
    int fd = open("/dev/fb", O_RDWR);
    if (fd >= 0){ g_fb = mmap(0, FB_W * FB_H * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); if (g_fb == MAP_FAILED) g_fb = NULL; }
    if (!g_fb) return;
    printf("[VT] start\n"); FL();
    yuv_init();
    input_open();
    int selftest = access(FLAG_PATH, F_OK) == 0;
    if (selftest) unlink(FLAG_PATH);
    FILE *lg = fopen(LOG_PATH, "w");
    scan();
    if (!g_nf){
        clear(0);
        text("VideoTEST", 4, 80, RGB(120,200,255), 0);
        text("zadna videa v", 4, 100, 0xFFFF, 0);
        text(VIDEO_DIR, 4, 112, 0xFFFF, 0);
        text("(*.mpg MPEG1, napr. 320x176)", 4, 124, 0xFFFF, 0);
        text("cervene X = konec", 4, 150, RGB(255,220,0), 0);
        if (lg) fprintf(lg, "zadna videa\nVIDEOTEST: done\n");
        if (!selftest) while (input_poll(500) != K_EXIT);
    } else if (selftest){
        g_fast = 1;
        play(g_files[0], 1, lg);
        if (lg) fprintf(lg, "VIDEOTEST: done\n");
    } else {
        int i = 0;
        for (;;){
            int r = play(g_files[i], 0, lg);
            if (r == K_EXIT) break;
            i = r == K_PREV ? (i + g_nf - 1) % g_nf : (i + 1) % g_nf;
        }
    }
    if (lg) fclose(lg);
    for (int i = 0; i < g_nin; i++) close(g_in[i]);
    printf("[VT] konec\n"); FL();
#endif
}
#ifndef VT_HOSTTEST
int main(void){ _init(); return 0; }
#endif
