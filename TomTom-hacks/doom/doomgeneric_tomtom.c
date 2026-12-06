/* doomgeneric frontend pro TomTom ONE XXL (480x272 RGB565, odporovy dotyk = 1 bod).
 *
 * Rozlozeni dotyku (souradnice displeje):
 *   x < 170          joystick: stred (85,150) -> sipky (chuze/otaceni, v menu pohyb)
 *   170..330, y<136  USE (otevrit dvere) + 'y' (potvrzeni v dialozich)
 *   170..330, y>=136 TAB (mapa)
 *   x >= 330, y<70   vlevo: dalsi zbran, vpravo (x>=405): ESC (menu)
 *   x >= 330, y>=70  FIRE + ENTER (strelba, v menu potvrzeni)
 *
 * Parametr -trenink: pres hru se kresli popsane zony a nazev prave mackane klavesy.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "doomgeneric.h"
#include "doomkeys.h"
#include "m_argv.h"
#include "../font5x7.h"

#define W 480
#define H 272
#define GW 435                  /* sirka obrazu hry po zvetseni 320x200 -> 435x272 */
#define GX ((W - GW) / 2)

long tt_ioctl(int fd, unsigned long req, void *arg);
void *tt_mmap(void *addr, unsigned long len, int prot, int flags, int fd, long off);
int tt_nanosleep(long sec, long nsec);
int tt_open(const char *p, int linux_flags);
int _read(int fd, void *b, size_t n);

struct input_event { unsigned sec, usec; unsigned short type, code; int value; };

static unsigned short *fb;
static int evfd = -1;
static int raw_x, raw_y, touching;
/* kalibrace z test3 (tscal.txt): swap ax cx ay cy, x = (ax*raw + cx) >> 16 */
static long cal_swap = 0, cal_ax = -33912, cal_cx = 32565736, cal_ay = -20832, cal_cy = 19662016;

static unsigned short xmap[GW];
static unsigned short ymap[H];

/* --- fronta klaves --- */
#define KQ 32
static unsigned short kq[KQ];
static unsigned kq_w, kq_r;
static void kpush(int pressed, unsigned char key) {
    kq[kq_w++ % KQ] = (pressed << 8) | key;
}

/* virtualni tlacitka; kazde ma doom klavesu, stav drzeni */
enum { V_UP, V_DOWN, V_LEFT, V_RIGHT, V_USE, V_Y, V_MAP, V_WEAP, V_ESC, V_FIRE, V_ENTER, V_N };
static const unsigned char vkey[V_N] = {
    KEY_UPARROW, KEY_DOWNARROW, KEY_LEFTARROW, KEY_RIGHTARROW,
    KEY_USE, 'y', KEY_TAB, '1', KEY_ESCAPE, KEY_FIRE, KEY_ENTER,
};
static unsigned char vstate[V_N];
static int training;                    /* -trenink: kreslit popsane zony */
static int touch_sx = -1, touch_sy;     /* posledni dotyk v souradnicich displeje */
static unsigned char weap_key = '1';    /* klavesa, ktera byla poslana pri stisku V_WEAP */
static int weap_next = 2;

static void load_cal(void) {
    FILE *f = fopen("/mnt/sdcard/tscal.txt", "r");
    if (!f) return;
    long s, a, b, c, d;
    if (fscanf(f, "%ld %ld %ld %ld %ld", &s, &a, &b, &c, &d) == 5) {
        cal_swap = s; cal_ax = a; cal_cx = b; cal_ay = c; cal_cy = d;
    }
    fclose(f);
}

static void touch_read(void) {
    struct input_event e[16];
    int n;
    while ((n = _read(evfd, e, sizeof e)) > 0) {
        for (int i = 0; i < n / (int)sizeof e[0]; i++) {
            if (e[i].type != 3) continue;
            if (e[i].code == 0) raw_x = e[i].value;
            else if (e[i].code == 1) raw_y = e[i].value;
            else if (e[i].code == 0x18) touching = e[i].value > 0;
        }
    }
}

static void touch_pos(int *x, int *y) {
    int u = cal_swap ? raw_y : raw_x, v = cal_swap ? raw_x : raw_y;
    *x = (cal_ax * u + cal_cx) >> 16;
    *y = (cal_ay * v + cal_cy) >> 16;
}

static void update_keys(void) {
    unsigned char want[V_N] = {0};
    touch_read();
    if (touching) {
        int x, y;
        touch_pos(&x, &y);
        touch_sx = x; touch_sy = y;
        if (x < 170) {
            int dx = x - 85, dy = y - 150;
            if (dy < -22) want[V_UP] = 1;
            if (dy > 22) want[V_DOWN] = 1;
            if (dx < -22) want[V_LEFT] = 1;
            if (dx > 22) want[V_RIGHT] = 1;
        } else if (x < 330) {
            if (y < 136) { want[V_USE] = 1; want[V_Y] = 1; }
            else want[V_MAP] = 1;
        } else if (y < 70) {
            if (x >= 405) want[V_ESC] = 1;
            else want[V_WEAP] = 1;
        } else {
            want[V_FIRE] = 1; want[V_ENTER] = 1;
        }
    }
    if (!touching) touch_sx = -1;
    for (int i = 0; i < V_N; i++) {
        if (want[i] == vstate[i]) continue;
        vstate[i] = want[i];
        unsigned char k = vkey[i];
        if (i == V_WEAP) {
            if (want[i]) { weap_key = '0' + weap_next; weap_next = weap_next % 7 + 1; }
            k = weap_key;
        }
        kpush(want[i], k);
    }
}

/* ikonky v bocnich pruzich (22 px), at je videt kde co je */
static void fill(int x0, int y0, int w, int h, unsigned short c) {
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++) fb[y * W + x] = c;
}
static void draw_bars(void) {
    fill(0, 0, GX, H, 0x0000);
    fill(GX + GW, 0, W - GX - GW, H, 0x0000);
    /* vlevo: joystick sipky */
    fill(6, 150 - 60, 10, 30, 0x4208);   /* nahoru */
    fill(6, 150 + 30, 10, 30, 0x4208);   /* dolu */
    fill(4, 145, 14, 10, 0x2104);
    /* vpravo: ESC (cervena), zbran (zluta), FIRE (oranzova) */
    int rx = GX + GW + 4;
    fill(rx, 6, 14, 28, 0x8000);
    fill(rx, 38, 14, 28, 0x8400);
    fill(rx, 90, 14, 170, 0x9A00);
}

/* --- treninkovy overlay --- */
static void hline(int x0, int x1, int y, unsigned short c) { for (int x = x0; x <= x1; x++) fb[y * W + x] = c; }
static void vline(int x, int y0, int y1, unsigned short c) { for (int y = y0; y <= y1; y++) fb[y * W + x] = c; }
static void rect(int x0, int y0, int x1, int y1, unsigned short c) {
    hline(x0, x1, y0, c); hline(x0, x1, y1, c); vline(x0, y0, y1, c); vline(x1, y0, y1, c);
}
static void tint(int x0, int y0, int x1, int y1, unsigned short c) {   /* 50% prolnuti */
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            unsigned short *p = &fb[y * W + x];
            *p = ((*p >> 1) & 0x7BEF) + ((c >> 1) & 0x7BEF);
        }
}
static void label(int cx, int y, const char *t, int sc, unsigned short c) {
    font5x7_text(fb, W, H, cx + 1, y + 1, t, sc, 0x0000);              /* stin */
    font5x7_text(fb, W, H, cx, y, t, sc, c);
}

static void draw_training(void) {
    const unsigned short Z = 0xFFFF, T = 0xFFE0, HL = 0x07E0;
    /* zvyrazneni aktivni zony */
    if (vstate[V_USE]) tint(170, 0, 329, 135, HL);
    if (vstate[V_MAP]) tint(170, 136, 329, H - 1, HL);
    if (vstate[V_ESC]) tint(405, 0, W - 1, 69, 0xF800);
    if (vstate[V_WEAP]) tint(330, 0, 404, 69, HL);
    if (vstate[V_FIRE]) tint(330, 70, W - 1, H - 1, 0xF800);
    /* hranice zon */
    vline(170, 0, H - 1, Z); vline(330, 0, H - 1, Z);
    hline(170, 329, 136, Z); hline(330, W - 1, 70, Z); vline(405, 0, 69, Z);
    /* joystick: kriz a mrtva zona kolem stredu (85,150) */
    rect(85 - 22, 150 - 22, 85 + 22, 150 + 22, Z);
    if (vstate[V_UP]) tint(0, 0, 169, 127, HL);
    if (vstate[V_DOWN]) tint(0, 173, 169, H - 1, HL);
    if (vstate[V_LEFT]) tint(0, 128, 62, 172, HL);
    if (vstate[V_RIGHT]) tint(108, 128, 169, 172, HL);
    label(85, 60, "^", 3, T); label(85, 82, "DOPREDU", 2, T);
    label(85, 205, "DOZADU", 2, T); label(85, 225, "_", 3, T);
    label(32, 140, "<", 3, T); label(140, 140, ">", 3, T);
    label(85, 254, "OTACENI", 1, T);
    label(250, 50, "POUZIT", 2, T); label(250, 72, "DVERE", 1, T); label(250, 84, "ANO = Y", 1, T);
    label(250, 190, "MAPA", 2, T);
    label(367, 22, "ZBRAN", 2, T); label(442, 22, "MENU", 2, T); label(442, 42, "ESC", 1, T);
    label(405, 150, "STRELBA", 2, T); label(405, 172, "ENTER", 1, T);
    /* nazev prave mackane klavesy nahore uprostred */
    static const char *const names[V_N] = {
        "DOPREDU", "DOZADU", "VLEVO", "VPRAVO", "POUZIT", 0, "MAPA", "ZBRAN", "MENU", "STRELBA", 0,
    };
    char buf[48]; int n = 0;
    for (int i = 0; i < V_N; i++)
        if (vstate[i] && names[i]) {
            const char *t = names[i];
            if (n) buf[n++] = ' ';
            while (*t && n < 40) buf[n++] = *t++;
        }
    buf[n] = 0;
    if (n) { tint(GX, 2, GX + GW - 1, 24, 0x0000); label(W / 2, 6, buf, 2, 0xFFFF); }
    if (touch_sx >= 0) {                                                /* kde je prst */
        int x = touch_sx < 6 ? 6 : touch_sx > W - 7 ? W - 7 : touch_sx;
        int y = touch_sy < 6 ? 6 : touch_sy > H - 7 ? H - 7 : touch_sy;
        hline(x - 6, x + 6, y, 0xF81F); vline(x, y - 6, y + 6, 0xF81F);
    }
}

void DG_Init(void) {
    int fd = tt_open("/dev/fb", 2);
    if (fd < 0) { printf("fb open fail\n"); exit(1); }
    fb = tt_mmap(0, W * H * 2, 3, 1, fd, 0);
    if (fb == (void *)-1) { printf("fb mmap fail\n"); exit(1); }
    evfd = tt_open("/dev/input/event0", 04000);
    if (evfd < 0) printf("event0 open fail\n");
    load_cal();
    for (int x = 0; x < GW; x++) xmap[x] = x * DOOMGENERIC_RESX / GW;
    for (int y = 0; y < H; y++) ymap[y] = y * DOOMGENERIC_RESY / H;
    draw_bars();
    training = M_CheckParm("-trenink") > 0;
    printf("DG_Init ok, cal %ld %ld %ld %ld %ld\n", cal_swap, cal_ax, cal_cx, cal_ay, cal_cy);
}

void DG_DrawFrame(void) {
    const uint32_t *src = DG_ScreenBuffer;
    for (int y = 0; y < H; y++) {
        const uint32_t *row = src + ymap[y] * DOOMGENERIC_RESX;
        unsigned short *d = fb + y * W + GX;
        for (int x = 0; x < GW; x++) {
            uint32_t c = row[xmap[x]];
            d[x] = ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F);
        }
    }
    update_keys();
    if (training) { draw_bars(); draw_training(); }
}

void DG_SleepMs(uint32_t ms) { tt_nanosleep(ms / 1000, (ms % 1000) * 1000000L); }

uint32_t DG_GetTicksMs(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

int DG_GetKey(int *pressed, unsigned char *key) {
    if (kq_r == kq_w) { update_keys(); if (kq_r == kq_w) return 0; }
    unsigned short v = kq[kq_r++ % KQ];
    *pressed = v >> 8;
    *key = v & 0xff;
    return 1;
}

void DG_SetWindowTitle(const char *title) {}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    doomgeneric_Create(argc, argv);
    for (;;) doomgeneric_Tick();
    return 0;
}
