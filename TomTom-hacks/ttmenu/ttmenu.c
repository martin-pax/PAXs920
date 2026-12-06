/* TomTom spousteci menu: vlevo DOOM, vpravo NAVIGACE; bez dotyku za 6 s navigace.
 * Navratovy kod: 1 = DOOM, 0 = navigace. Freestanding, OABI syscally (oabi.h). */
#include "oabi.h"

#define W 480
#define H 272
#define O_RDONLY 0
#define O_RDWR 2
#define O_NONBLOCK 04000

struct input_event { unsigned sec, usec; unsigned short type, code; int value; };
static unsigned short *fb;

/* 5x7 font jen pro potrebna pismena */
static const char *glyph(char c) {
    switch (c) {
    case 'D': return "11110100011000110001100011000111110";
    case 'O': return "01110100011000110001100011000101110";
    case 'M': return "10001110111010110001100011000110001";
    case 'N': return "10001110011010110011100011000110001";
    case 'A': return "01110100011000111111100011000110001";
    case 'V': return "10001100011000110001100010101000100";
    case 'I': return "01110001000010000100001000010001110";
    case 'G': return "01110100011000010111100011000101111";
    case 'C': return "01110100011000010000100001000101110";
    case 'E': return "11111100001000011110100001000011111";
    }
    return "00000000000000000000000000000000000";
}
static void fill(int x0, int y0, int w, int h, unsigned short c) {
    for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++)
        if (x >= 0 && x < W && y >= 0 && y < H) fb[y * W + x] = c;
}
static void text(int cx, int y, const char *s, int sc, unsigned short c) {
    int n = 0; while (s[n]) n++;
    int x = cx - (n * 6 * sc) / 2;
    for (; *s; s++, x += 6 * sc) {
        const char *g = glyph(*s);
        for (int r = 0; r < 7; r++) for (int k = 0; k < 5; k++)
            if (g[r * 5 + k] == '1') fill(x + k * sc, y + r * sc, sc, sc, c);
    }
}
static void sleep_ms(long ms) { long ts[2] = {0, ms * 1000000}; sc_nanosleep((long)ts, 0, 0, 0, 0, 0); }

/* kalibrace stejna jako v doomu (vychozi hodnoty z test3) */
static long cal_ax = -33912, cal_cx = 32565736;

void main_c(void) {
    int fd = sc_open((long)"/dev/fb", O_RDWR, 0, 0, 0, 0);
    if (fd < 0) sc_exit(0, 0, 0, 0, 0, 0);
    fb = (unsigned short *)sc_mmap2(0, W * H * 2, 3, 1, fd, 0);
    if ((unsigned long)fb > 0xfffff000UL) sc_exit(0, 0, 0, 0, 0, 0);
    int ev = sc_open((long)"/dev/input/event0", O_RDONLY | O_NONBLOCK, 0, 0, 0, 0);

    fill(0, 0, W, H, 0x0000);
    fill(8, 8, 228, 230, 0x9000);  text(122, 100, "DOOM", 7, 0xFFFF);
    fill(244, 8, 228, 230, 0x0300); text(358, 110, "NAVIGACE", 3, 0xFFFF);

    int rawx = -1, down = 0, choice = 0;
    for (int t = 0; t < 300; t++) {                 /* 300 x 20 ms = 6 s */
        fill(8, 248, 464, 16, 0x2104);
        fill(8, 248, 464 - t * 464 / 300, 16, 0xFFE0);
        struct input_event e[8]; long n;
        while (ev >= 0 && (n = sc_read(ev, (long)e, sizeof e, 0, 0, 0)) > 0)
            for (int i = 0; i < n / 16; i++) {
                if (e[i].type == 3 && e[i].code == 0) rawx = e[i].value;
                if (e[i].type == 3 && e[i].code == 0x18) {
                    if (e[i].value > 0) down = 1;
                    else if (down && rawx >= 0) {   /* po pusteni vyhodnotit */
                        int x = (cal_ax * rawx + cal_cx) >> 16;
                        choice = x < W / 2 ? 1 : 2;
                    }
                }
            }
        if (choice) break;
        sleep_ms(20);
    }
    fill(0, 0, W, H, 0x0000);
    if (choice == 1) text(240, 120, "DOOM", 4, 0xF800);
    sc_exit(choice == 1, 0, 0, 0, 0, 0);
}

__asm__(".global _start\n_start:\n  bl main_c\n");
