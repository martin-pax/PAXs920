/* TomTom hello: vyplni framebuffer barevnymi pruhy, 10 s ceka, loguje info. */
#include "oabi.h"

#define O_RDONLY 0
#define O_RDWR 2
#define O_WRONLY 1
#define O_CREAT 0100
#define O_TRUNC 01000
#define FBIOGET_VSCREENINFO 0x4600
#define FBIOGET_FSCREENINFO 0x4602

struct fb_bitfield { unsigned offset, length, msb_right; };
struct fb_var_screeninfo {
    unsigned xres, yres, xres_virtual, yres_virtual, xoffset, yoffset;
    unsigned bits_per_pixel, grayscale;
    struct fb_bitfield red, green, blue, transp;
    unsigned nonstd, activate, height, width, accel_flags;
    unsigned pad[13];
};
struct fb_fix_screeninfo {
    char id[16]; ulong smem_start; unsigned smem_len, type, type_aux, visual;
    unsigned short xpanstep, ypanstep, ywrapstep; unsigned line_length;
    ulong mmio_start; unsigned mmio_len, accel; unsigned short reserved[3];
};

static int logfd = -1;
static unsigned slen(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static void out(const char *s) { if (logfd >= 0) sc_write(logfd, (long)s, slen(s), 0, 0, 0); }
static void outn(const char *k, unsigned v) {
    char b[16]; int i = 15; b[i] = 0;
    do { b[--i] = '0' + v % 10; v /= 10; } while (v);
    out(k); out(&b[i]); out("\n");
}

void main_c(void) {
    logfd = sc_open((long)"/mnt/sdcard/hello_log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0, 0);
    out("hello z OABI binarky\n");
    const char *dev = "/dev/fb";
    int fd = sc_open((long)dev, O_RDWR, 0, 0, 0, 0);
    if (fd < 0) { dev = "/dev/fb0"; fd = sc_open((long)dev, O_RDWR, 0, 0, 0, 0); }
    if (fd < 0) { outn("fb open fail ", -fd); sc_exit(1, 0, 0, 0, 0, 0); }
    out("fb: "); out(dev); out("\n");
    struct fb_var_screeninfo v; struct fb_fix_screeninfo f;
    sc_ioctl(fd, FBIOGET_VSCREENINFO, (long)&v, 0, 0, 0);
    sc_ioctl(fd, FBIOGET_FSCREENINFO, (long)&f, 0, 0, 0);
    outn("xres ", v.xres); outn("yres ", v.yres); outn("bpp ", v.bits_per_pixel);
    outn("line ", f.line_length); outn("smem ", f.smem_len);
    outn("r.off ", v.red.offset); outn("g.off ", v.green.offset); outn("b.off ", v.blue.offset);
    long p = sc_mmap2(0, f.smem_len, 3 /*RW*/, 1 /*SHARED*/, fd, 0);
    if ((unsigned long)p > 0xfffff000UL) { outn("mmap fail ", -p); sc_exit(1, 0, 0, 0, 0, 0); }
    unsigned char *fb = (unsigned char *)p;
    static const unsigned short col[8] = {0xF800, 0x07E0, 0x001F, 0xFFE0, 0xF81F, 0x07FF, 0xFFFF, 0x0000};
    for (unsigned y = 0; y < v.yres; y++)
        for (unsigned x = 0; x < v.xres; x++) {
            unsigned short c = col[x * 8 / v.xres];
            if (v.bits_per_pixel == 16) ((unsigned short *)(fb + y * f.line_length))[x] = c;
            else ((unsigned *)(fb + y * f.line_length))[x] =
                ((c >> 11) << 19) | (((c >> 5) & 63) << 10) | ((c & 31) << 3);
        }
    out("kresleni hotovo, cekam 10 s\n");
    long ts[2] = {10, 0};
    sc_nanosleep((long)ts, 0, 0, 0, 0, 0);
    out("konec\n");
    sc_close(logfd, 0, 0, 0, 0, 0);
    sc_exit(0, 0, 0, 0, 0, 0);
}

__asm__(".global _start\n_start:\n  bl main_c\n");
