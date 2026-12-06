// ======================================================================
// ANISmikroprint.c
// ZX Spectrum "PRINT64" font (4x8 px) + UTF-8 box drawing (E2 94 / E2 95)
// Integer-only, bez floatů, s CSI parserem, diagnostikou a statistikou.
// Autor: Martin Černý OK1VHB 2025
// ======================================================================

#define _XOPEN_SOURCE 600
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdbool.h>

// ----------------------------------------------------------------------
// ZX PRINT64 font (ASCII 32–127)
// ----------------------------------------------------------------------
static const uint8_t p64_charset[48][7] = {
 {2,2,2,2,0,2,0}, {80,82,7,2,7,2,0}, {37,113,66,114,20,117,32},
 {34,84,32,96,80,96,0}, {36,66,66,66,66,36,0}, {0,82,34,119,34,82,0},
 {0,0,0,7,32,32,64}, {1,1,2,2,100,100,0}, {34,86,82,82,82,39,0},
 {34,85,18,33,69,114,0}, {87,84,118,17,21,18,0}, {55,65,97,82,84,36,0},
 {34,85,37,83,85,34,0}, {0,2,32,0,34,2,4}, {0,16,39,64,39,16,0},
 {2,69,33,18,32,66,0}, {98,149,183,181,133,101,0}, {98,85,100,84,85,98,0},
 {103,84,86,84,84,103,0}, {114,69,116,71,69,66,0}, {87,82,114,82,82,87,0},
 {53,21,22,21,85,37,0}, {69,71,71,69,69,117,0}, {82,85,117,117,85,82,0},
 {98,85,82,97,85,82,0}, {117,37,37,37,37,34,0}, {85,85,85,87,39,37,0},
 {85,85,37,82,82,82,0}, {119,20,36,36,68,119,0}, {71,65,33,33,17,23,0},
 {32,112,32,32,32,47,0}, {32,86,65,99,69,115,0}, {64,66,101,84,85,98,0},
 {16,18,53,86,84,35,0}, {32,82,69,101,67,69,2}, {66,64,102,82,82,87,0},
 {20,4,53,22,21,85,32}, {64,69,71,71,85,37,0}, {0,98,85,85,85,82,0},
 {0,99,85,85,99,65,65}, {0,99,84,66,65,70,0}, {64,117,69,69,85,34,0},
 {0,85,85,87,39,37,0}, {0,85,85,35,81,85,2}, {0,113,18,38,66,113,0},
 {32,36,34,35,34,36,0}, {6,169,86,12,6,9,6}
};

// ----------------------------------------------------------------------
// Statistika
// ----------------------------------------------------------------------
static struct {
    unsigned int total_bytes;
    unsigned int printed_chars;
    unsigned int esc_sequences;
    unsigned int esc_cursor;
    unsigned int esc_color;
    unsigned int esc_clear;
    unsigned int esc_other;
    unsigned int utf8_seq;
    unsigned int unknown_chars;
} stats;

// ----------------------------------------------------------------------
// Dekódování fontu
// ----------------------------------------------------------------------
static void decode_p64(uint8_t out_rows[8], unsigned char ch) {
    memset(out_rows, 0, 8);
    if (ch < 32 || ch > 127) return;
    int index = (ch - 32) / 2;
    int side  = (ch - 32) & 1;
    const uint8_t *src = p64_charset[index];
    for (int r = 0; r < 7; r++) {
        uint8_t b = src[r];
        uint8_t nib = side ? (b & 0x0F) : (b >> 4);
        out_rows[r] = nib & 0x0F;
    }
}

// ----------------------------------------------------------------------
// Kreslení znaku (s klipováním do FB)
// ----------------------------------------------------------------------
static void draw_p64(uint16_t *fb, int pitch, int x, int y,
                     const uint8_t rows[8],
                     uint16_t fg, uint16_t bg,
                     int xres, int yres, int *did_draw) {
    // klip: pokud mimo, nekreslit (ale vrátit did_draw=0)
    if (x < 0 || y < 0 || x + 4 > xres || y + 8 > yres) {
        if (did_draw) *did_draw = 0;
        return;
    }
    if (did_draw) *did_draw = 1;
    for (int r = 0; r < 8; r++) {
        uint8_t bits = rows[r];
        int base = (y + r) * pitch + x;
        for (int c = 0; c < 4; c++) {
            uint16_t color = (bits & (1 << (3 - c))) ? fg : bg;
            fb[base + c] = color;
        }
    }
}

// ----------------------------------------------------------------------
// Debug výpis jednoho znaku
// ----------------------------------------------------------------------
static void debug_glyph(uint16_t x, uint16_t y, const uint8_t rows[8], int drew) {
    if (drew)
        printf("[FBLOG] Drawing glyph at %u,%u\n", x, y);
    else
        printf("[FBLOG] [SKIP OOB] glyph at %u,%u\n", x, y);
    for (int r = 0; r < 8; r++) {
        uint8_t bits = rows[r];
        printf("  row %d: bits=0x%02X  ", r, bits);
        for (int b = 3; b >= 0; b--)
            putchar((bits & (1 << b)) ? '#' : '.');
        putchar('\n');
    }
}

// ----------------------------------------------------------------------
// Načtení souboru
// ----------------------------------------------------------------------
static int load_file(const char *path, uint8_t **data, size_t *len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) { perror("open input"); return -1; }
    off_t size = lseek(fd, 0, SEEK_END);
    if (size < 0) { perror("lseek"); close(fd); return -1; }
    if (lseek(fd, 0, SEEK_SET) < 0) { perror("lseek"); close(fd); return -1; }
    *data = (uint8_t*)malloc((size_t)size);
    if (!*data) { close(fd); return -1; }
    ssize_t r = read(fd, *data, (size_t)size);
    close(fd);
    if (r < 0) { perror("read"); free(*data); return -1; }
    *len = (size_t)r;
    return 0;
}

// ----------------------------------------------------------------------
// Pomocné: číslo z ASCII (bez float, čistě int)
// ----------------------------------------------------------------------
static int parse_uint(const uint8_t *buf, size_t len, size_t *pos) {
    int v = 0;
    size_t i = *pos;
    while (i < len && buf[i] >= '0' && buf[i] <= '9') {
        v = v * 10 + (buf[i] - '0');
        i++;
    }
    *pos = i;
    return v;
}

// ----------------------------------------------------------------------
// Hlavní funkce
// ----------------------------------------------------------------------
int _init() {
    printf("[INFO] ANISmikroprint start\n");

    int fb_fd = open("/dev/fb", O_RDWR);
    if (fb_fd < 0) { perror("open /dev/fb"); return 1; }

    struct fb_var_screeninfo vinfo;
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        perror("FBIOGET_VSCREENINFO");
        close(fb_fd);
        return 1;
    }

    size_t fb_size = (size_t)vinfo.xres * vinfo.yres * vinfo.bits_per_pixel / 8;
    uint16_t *fb = mmap(0, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb == MAP_FAILED) {
        perror("mmap framebuffer");
        close(fb_fd);
        return 1;
    }

    // clear FB
    for (size_t i = 0; i < (size_t)vinfo.xres * vinfo.yres; i++)
        fb[i] = 0x0000;

    // načíst data
    uint8_t *buf; size_t len;
    if (load_file("fbterm.log", &buf, &len) < 0) {
        fprintf(stderr, "[ERR] Soubor 'fbterm.log' nelze načíst.\n");
        munmap(fb, fb_size);
        close(fb_fd);
        return 1;
    }
    printf("[INFO] Načteno %zu bajtů\n", len);

    int x = 0, y = 0; // v pixelech (4×8 grid)
    for (size_t i = 0; i < len; i++) {
        uint8_t c = buf[i];
        stats.total_bytes++;

        // ESC sekvence (CSI)
        if (c == 0x1B && i + 1 < len && buf[i+1] == '[') {
            stats.esc_sequences++;
            size_t j = i + 2;
            // hledej finální byte 0x40–0x7E
            int params[8]; int pn = 0;
            memset(params, 0, sizeof(params));
            bool have_num = false;
            while (j < len && !(buf[j] >= 0x40 && buf[j] <= 0x7E)) {
                if (buf[j] >= '0' && buf[j] <= '9') {
                    size_t p0 = j;
                    int v = parse_uint(buf, len, &j);
                    if (pn < 8) params[pn++] = v;
                    have_num = true;
                    continue;
                }
                if (buf[j] == ';') { if (!have_num && pn < 8) params[pn++] = 0; have_num = false; j++; continue; }
                // jiný meziznak
                j++;
            }
            if (j >= len) { i = len - 1; break; }
            uint8_t final = buf[j];

            switch (final) {
                case 'H': // CUP
                case 'f': {
                    stats.esc_cursor++;
                    int row = (pn >= 1 && params[0] > 0) ? params[0] : 1;
                    int col = (pn >= 2 && params[1] > 0) ? params[1] : 1;
                    x = (col - 1) * 4;
                    y = (row - 1) * 8;
                } break;

                case 'J': { // ED
                    stats.esc_clear++;
                    int mode = (pn >= 1) ? params[0] : 0;
                    if (mode == 2 || mode == 0) {
                        for (size_t k = 0; k < (size_t)vinfo.xres * vinfo.yres; k++)
                            fb[k] = 0x0000;
                        x = 0; y = 0;
                    }
                } break;

                case 'K': { // EL – ignorujeme obsah, jen statistika
                    stats.esc_clear++;
                } break;

                case 'm': { // SGR – barvy ignorujeme, jen statistika
                    stats.esc_color++;
                } break;

                default:
                    stats.esc_other++;
                    break;
            }
            i = j; // přeskoč celou CSI
            continue;
        }

        // UTF-8 box drawing (E2 94 xx / E2 95 xx)
        if (c == 0xE2 && i + 2 < len) {
            uint8_t mid = buf[i + 1];
            uint8_t low = buf[i + 2];
            if (mid == 0x94 || mid == 0x95) {
                stats.utf8_seq++;
                i += 2;

                unsigned char mapped = 0;
                // jednoduché ┌ ┐ └ ┘ ─ │
                if (mid == 0x94) switch (low) {
                    case 0x8C: mapped = 218; break; // ┌
                    case 0x90: mapped = 191; break; // ┐
                    case 0x94: mapped = 192; break; // └
                    case 0x98: mapped = 217; break; // ┘
                    case 0x80: mapped = 196; break; // ─
                    case 0x82: mapped = 179; break; // │
                }
                // dvojité ╔ ╗ ╚ ╝ ═ ║
                if (mid == 0x95) switch (low) {
                    case 0x94: mapped = 201; break; // ╔
                    case 0x97: mapped = 187; break; // ╗
                    case 0x9A: mapped = 200; break; // ╚
                    case 0x9D: mapped = 188; break; // ╝
                    case 0xA0: mapped = 205; break; // ═
                    case 0x91: mapped = 186; break; // ║
                }

                if (!mapped) { stats.unknown_chars++; continue; }

                uint8_t rows[8];
                decode_p64(rows, (mapped & 0x7F));
                int drew = 0;
                draw_p64(fb, vinfo.xres, x, y, rows, 0xFFFF, 0x0000,
                         (int)vinfo.xres, (int)vinfo.yres, &drew);
                debug_glyph((uint16_t)x, (uint16_t)y, rows, drew);

                x += 4;
                if (x + 4 > (int)vinfo.xres) { x = 0; y += 8; }
                // NEPŘERUŠUJEME – jen clipujeme
                continue;
            }
        }

        // tisknutelné ASCII (užitečné třeba pro nápisy)
        if (c >= 32 && c <= 126) {
            stats.printed_chars++;
            uint8_t rows[8];
            decode_p64(rows, c);
            int drew = 0;
            draw_p64(fb, vinfo.xres, x, y, rows, 0xFFFF, 0x0000,
                     (int)vinfo.xres, (int)vinfo.yres, &drew);
            debug_glyph((uint16_t)x, (uint16_t)y, rows, drew);

            x += 4;
            if (x + 4 > (int)vinfo.xres) { x = 0; y += 8; }
        } else {
            stats.unknown_chars++;
        }
    }

    free(buf);

    // Statistika
    printf("\n[DEBUG SUMMARY]\n");
    printf("==============================\n");
    printf("  Bytes processed : %u\n", stats.total_bytes);
    printf("  Printed chars   : %u\n", stats.printed_chars);
    printf("  ESC found       : %u\n", stats.esc_sequences);
    printf("------------------------------\n");
    printf("  ESC[H/f cursor  : %u\n", stats.esc_cursor);
    printf("  ESC[m (color)   : %u\n", stats.esc_color);
    printf("  ESC[J/K (clear) : %u\n", stats.esc_clear);
    printf("  ESC other       : %u\n", stats.esc_other);
    printf("------------------------------\n");
    printf("  UTF-8 seq (E2)  : %u\n", stats.utf8_seq);
    printf("  Unknown chars   : %u\n", stats.unknown_chars);
    printf("==============================\n");
    printf("[INFO] Vše vykresleno, čekám 5 s…\n");
    fflush(stdout);

    usleep(5000000);
    munmap(fb, fb_size);
    close(fb_fd);
    return 0;
}

