/* TomTom test3: kalibrace dotyku (event0), kresleni prstem, stereo zvuk, /dev/acc.
 * Kalibrace se ulozi do /mnt/sdcard/tscal.txt: "ax bx cx ay by cy" (x = (ax*rx + bx*ry + cx) >> 16). */
#include "oabi.h"

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0100
#define O_TRUNC 01000
#define O_NONBLOCK 04000
#define W 480
#define H 272

struct input_event { unsigned sec, usec; unsigned short type, code; int value; };

static int logfd = -1;
static unsigned slen(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static void out(const char *s) { sc_write(logfd, (long)s, slen(s), 0, 0, 0); }
static void outx(const unsigned char *p, int n) {
    static const char h[] = "0123456789abcdef"; char b[4];
    for (int i = 0; i < n; i++) { b[0] = h[p[i] >> 4]; b[1] = h[p[i] & 15]; b[2] = ' '; b[3] = 0; out(b); }
    out("\n");
}
static char *fmtn(char *p, long v) {          /* zapise cislo, vrati konec */
    char b[16]; int i = 15, neg = v < 0; unsigned long u = neg ? -v : v;
    do { b[--i] = '0' + u % 10; u /= 10; } while (u);
    if (neg) b[--i] = '-';
    while (i < 15) *p++ = b[i++];
    return p;
}
static void outn(const char *k, long v) { char b[16]; *fmtn(b, v) = 0; out(k); out(b); out(" "); }
static void sleep_ms(long ms) { long ts[2] = {ms / 1000, (ms % 1000) * 1000000}; sc_nanosleep((long)ts, 0, 0, 0, 0, 0); }

static unsigned short *fb;
static void clear(unsigned short c) { for (int i = 0; i < W * H; i++) fb[i] = c; }
static void box(int x, int y, int r, unsigned short c) {
    for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) {
        int px = x + i, py = y + j;
        if (px >= 0 && px < W && py >= 0 && py < H) fb[py * W + px] = c;
    }
}
static void cross(int x, int y, unsigned short c) {
    for (int i = -12; i <= 12; i++) { box(x + i, y, 1, c); box(x, y + i, 1, c); }
}

/* raw dotyk: vraci 1 = drzeno (rx,ry platne), 0 = pusteno, -1 = nic noveho */
static int evfd, rx, ry, down;
static int touch_poll(void) {
    struct input_event e[8]; int got = -1;
    long n;
    while ((n = sc_read(evfd, (long)e, sizeof e, 0, 0, 0)) > 0) {
        for (int i = 0; i < n / 16; i++) {
            if (e[i].type == 3 && e[i].code == 0) rx = e[i].value;
            if (e[i].type == 3 && e[i].code == 1) ry = e[i].value;
            if (e[i].type == 3 && e[i].code == 0x18) down = e[i].value > 0;
            if (e[i].type == 1) down = e[i].value;      /* BTN_TOUCH, kdyby byl */
        }
        got = down;
    }
    return got;
}

/* ceka na dotyk + pusteni, vrati prumer raw souradnic behem drzeni */
static void wait_tap(int *ox, int *oy) {
    long sx = 0, sy = 0, cnt = 0;
    for (;;) {
        int s = touch_poll();
        if (down) { sx += rx; sy += ry; cnt++; }
        else if (s == 0 && cnt > 3) break;
        sleep_ms(10);
    }
    *ox = sx / cnt; *oy = sy / cnt;
}

static void sound_test(void) {
    int fd = sc_open((long)"/dev/dsp", O_WRONLY, 0, 0, 0, 0);
    if (fd < 0) { outn("dsp open", fd); out("\n"); return; }
    int fmt = 0x10, st = 1, rate = 22050;
    sc_ioctl(fd, 0xc0045005, (long)&fmt, 0, 0, 0);
    sc_ioctl(fd, 0xc0045003, (long)&st, 0, 0, 0);       /* SNDCTL_DSP_STEREO = 1 */
    sc_ioctl(fd, 0xc0045002, (long)&rate, 0, 0, 0);
    outn("fmt", fmt); outn("stereo", st); outn("rate", rate); out("\n");
    static short buf[2205 * 2];
    for (int k = 0; k < 10; k++) {                      /* 1 s: 10 tonu stoupajici stupnici */
        int per = rate / (440 + k * 50);
        for (int i = 0; i < 2205; i++) buf[2 * i] = buf[2 * i + 1] = (i % per) < per / 2 ? 5000 : -5000;
        sc_write(fd, (long)buf, sizeof buf, 0, 0, 0);
    }
    sc_close(fd, 0, 0, 0, 0, 0);
}

void main_c(void) {
    logfd = sc_open((long)"/mnt/sdcard/test3_log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0, 0);
    int fbfd = sc_open((long)"/dev/fb", O_RDWR, 0, 0, 0, 0);
    fb = (unsigned short *)sc_mmap2(0, W * H * 2, 3, 1, fbfd, 0);
    clear(0x0010);
    sound_test();

    int acc = sc_open((long)"/dev/acc", O_RDONLY | O_NONBLOCK, 0, 0, 0, 0);
    outn("acc", acc); out("\n");
    unsigned char ab[32];
    if (acc >= 0) { long n = sc_read(acc, (long)ab, sizeof ab, 0, 0, 0); outn("acc read", n); if (n > 0) outx(ab, n); else out("\n"); }

    evfd = sc_open((long)"/dev/input/event0", O_RDONLY | O_NONBLOCK, 0, 0, 0, 0);
    outn("event0", evfd); out("\n");
    if (evfd < 0) sc_exit(1, 0, 0, 0, 0, 0);
    while (touch_poll() >= 0) ;                         /* zahodit stare udalosti */

    /* 4 body kalibrace: levy horni, pravy horni, levy dolni, pravy dolni */
    static const int px[4] = {40, W - 40, 40, W - 40}, py[4] = {40, 40, H - 40, H - 40};
    int tx[4], ty[4];
    for (int i = 0; i < 4; i++) {
        clear(0x0010); cross(px[i], py[i], 0xF800);
        wait_tap(&tx[i], &ty[i]);
        outn("bod", i); outn("rx", tx[i]); outn("ry", ty[i]); out("\n");
        clear(0x07E0); sleep_ms(300);
    }
    /* linearni model, osy mozna prohozene: zjistime, ktery raw kanal se meni s obrazovkovym X */
    int dxx = (tx[1] + tx[3]) - (tx[0] + tx[2]), dyx = (ty[1] + ty[3]) - (ty[0] + ty[2]);
    int swap = (dyx < 0 ? -dyx : dyx) > (dxx < 0 ? -dxx : dxx);
    int ux[4], uy[4];                                   /* raw kanal pro X a Y obrazovky */
    for (int i = 0; i < 4; i++) { ux[i] = swap ? ty[i] : tx[i]; uy[i] = swap ? tx[i] : ty[i]; }
    int rxl = (ux[0] + ux[2]) / 2, rxr = (ux[1] + ux[3]) / 2;
    int ryt = (uy[0] + uy[1]) / 2, ryb = (uy[2] + uy[3]) / 2;
    /* x = 40 + (u - rxl) * (W-80) / (rxr - rxl) */
    long ax = ((long)(W - 80) << 16) / (rxr - rxl), cx = (40L << 16) - ax * rxl;
    long ay = ((long)(H - 80) << 16) / (ryb - ryt), cy = (40L << 16) - ay * ryt;
    outn("swap", swap); outn("ax", ax); outn("cx", cx); outn("ay", ay); outn("cy", cy); out("\n");

    int cf = sc_open((long)"/mnt/sdcard/tscal.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0, 0);
    char line[96], *p = line;
    p = fmtn(p, swap); *p++ = ' '; p = fmtn(p, ax); *p++ = ' '; p = fmtn(p, cx); *p++ = ' ';
    p = fmtn(p, ay); *p++ = ' '; p = fmtn(p, cy); *p++ = '\n';
    sc_write(cf, (long)line, p - line, 0, 0, 0); sc_close(cf, 0, 0, 0, 0, 0);

    /* 15 s kresleni prstem */
    clear(0x0000);
    for (int i = 0; i < 4; i++) cross(px[i], py[i], 0x001F);
    for (int t = 0; t < 1500; t++) {
        touch_poll();
        if (down) {
            int u = swap ? ry : rx, v = swap ? rx : ry;
            int x = (ax * u + cx) >> 16, y = (ay * v + cy) >> 16;
            box(x, y, 2, 0xFFE0);
        }
        if (t % 100 == 0) box(20 + t / 100 * 30, H - 6, 4, 0x07E0);
        sleep_ms(10);
    }
    out("konec\n");
    sc_exit(0, 0, 0, 0, 0, 0);
}

__asm__(".global _start\n_start:\n  bl main_c\n");
