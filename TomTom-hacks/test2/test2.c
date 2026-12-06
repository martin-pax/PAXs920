/* TomTom test2: dotyk (/dev/ts, event0), akcelerometr, zvuk (/dev/dsp).
 * 20 s: kresli body tam, kde je dotyk; loguje surova data do test2_log.txt. */
#include "oabi.h"

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0100
#define O_TRUNC 01000
#define O_NONBLOCK 04000

static int logfd = -1;
static unsigned slen(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static void out(const char *s) { sc_write(logfd, (long)s, slen(s), 0, 0, 0); }
static void outx(const unsigned char *p, int n) {
    static const char h[] = "0123456789abcdef"; char b[4];
    for (int i = 0; i < n; i++) { b[0] = h[p[i] >> 4]; b[1] = h[p[i] & 15]; b[2] = ' '; b[3] = 0; out(b); }
    out("\n");
}
static void outn(const char *k, long v) {
    char b[16]; int i = 15, neg = v < 0; unsigned long u = neg ? -v : v; b[i] = 0;
    do { b[--i] = '0' + u % 10; u /= 10; } while (u);
    if (neg) b[--i] = '-';
    out(k); out(&b[i]); out(" ");
}
static void sleep_ms(long ms) { long ts[2] = {ms / 1000, (ms % 1000) * 1000000}; sc_nanosleep((long)ts, 0, 0, 0, 0, 0); }

static unsigned short *fb;
static void box(int x, int y, unsigned short c) {
    for (int j = -3; j <= 3; j++) for (int i = -3; i <= 3; i++) {
        int px = x + i, py = y + j;
        if (px >= 0 && px < 480 && py >= 0 && py < 272) fb[py * 480 + px] = c;
    }
}

static void sound_test(void) {
    int fd = sc_open((long)"/dev/dsp", O_WRONLY, 0, 0, 0, 0);
    outn("dsp open", fd); out("\n");
    if (fd < 0) return;
    int fmt = 0x10, ch = 1, rate = 22050;                    /* AFMT_S16_LE, mono */
    outn("setfmt", sc_ioctl(fd, 0xc0045005, (long)&fmt, 0, 0, 0)); outn("fmt", fmt);
    outn("chan", sc_ioctl(fd, 0xc0045006, (long)&ch, 0, 0, 0)); outn("ch", ch);
    outn("speed", sc_ioctl(fd, 0xc0045002, (long)&rate, 0, 0, 0)); outn("rate", rate); out("\n");
    static short buf[2205];
    for (int k = 0; k < 10; k++) {                          /* 1 s, 440/880 Hz pipnuti */
        int per = rate / (k & 1 ? 880 : 440);
        for (int i = 0; i < 2205; i++) buf[i] = (i % per) < per / 2 ? 6000 : -6000;
        long w = sc_write(fd, (long)buf, sizeof buf, 0, 0, 0);
        if (k == 0) { outn("dsp write", w); out("\n"); }
    }
    sc_close(fd, 0, 0, 0, 0, 0);
}

void main_c(void) {
    logfd = sc_open((long)"/mnt/sdcard/test2_log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0, 0);
    int fbfd = sc_open((long)"/dev/fb", O_RDWR, 0, 0, 0, 0);
    fb = (unsigned short *)sc_mmap2(0, 480 * 272 * 2, 3, 1, fbfd, 0);
    for (int i = 0; i < 480 * 272; i++) fb[i] = 0x0010;     /* tmave modra = test2 bezi */

    sound_test();

    int ts = sc_open((long)"/dev/ts", O_RDONLY | O_NONBLOCK, 0, 0, 0, 0);
    int ev = sc_open((long)"/dev/input/event0", O_RDONLY | O_NONBLOCK, 0, 0, 0, 0);
    int ax = sc_open((long)"/dev/acc0_x", O_RDONLY | O_NONBLOCK, 0, 0, 0, 0);
    int ay = sc_open((long)"/dev/acc0_y", O_RDONLY | O_NONBLOCK, 0, 0, 0, 0);
    int az = sc_open((long)"/dev/acc0_z", O_RDONLY | O_NONBLOCK, 0, 0, 0, 0);
    outn("ts", ts); outn("event0", ev); outn("ax", ax); outn("ay", ay); outn("az", az); out("\n");

    int tslogs = 0, evlogs = 0;
    unsigned char b[64];
    for (int t = 0; t < 1000; t++) {                       /* 1000 x 20 ms = 20 s */
        long n;
        if (ts >= 0 && (n = sc_read(ts, (long)b, sizeof b, 0, 0, 0)) > 0) {
            if (tslogs < 60) { outn("TS n", n); outx(b, n); tslogs++; }
            short *s = (short *)b;                         /* odhad: pressure,x,y,pad */
            box(s[1] % 480, s[2] % 272, 0xFFE0);
        }
        if (ev >= 0 && (n = sc_read(ev, (long)b, sizeof b, 0, 0, 0)) > 0) {
            if (evlogs < 60) { outn("EV n", n); outx(b, n); evlogs++; }
        }
        if (t % 50 == 0) {                                 /* 1x za sekundu akcelerometr */
            int fds[3] = {ax, ay, az};
            out("ACC");
            for (int i = 0; i < 3; i++) {
                if (fds[i] < 0) continue;
                n = sc_read(fds[i], (long)b, 16, 0, 0, 0);
                out(" | "); outn("n", n); if (n > 0) outx(b, n); else out("\n");
            }
            out("\n");
            box(240 + (t / 50) * 10 - 100, 260, 0x07E0);   /* zeleny prubeh casu */
        }
        sleep_ms(20);
    }
    out("konec\n");
    sc_exit(0, 0, 0, 0, 0, 0);
}

__asm__(".global _start\n_start:\n  bl main_c\n");
