#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <math.h>
#include <termios.h>
#include <sys/select.h>
#include <stdint.h>
#include <errno.h>
#include <sys/statvfs.h>


#define FB_PATH "/dev/fb"
#define TTY_PATH "/dev/tty0"
#define SCREEN_WIDTH 320
#define SCREEN_HEIGHT 240
#define BPP 2 // Bytes per pixel for RGB565

typedef unsigned short color_t;

static struct termios oldt, newt;
double available_space_mb;

void initTermios(int echo) {
    tcgetattr(0, &oldt);
    newt = oldt;
    newt.c_lflag &= ~ICANON;
    newt.c_lflag &= echo ? ECHO : ~ECHO;
    tcsetattr(0, TCSANOW, &newt);
}

void resetTermios(void) {
    tcsetattr(0, TCSANOW, &oldt);
}

char getch() {
    char ch;
    initTermios(0);
    ch = getchar();
    resetTermios();
    return ch;
}

void draw_pixel(color_t *buffer, int x, int y, color_t color) {
    //if (x >= 0 && x < SCREEN_WIDTH && y >= 0 && y < SCREEN_HEIGHT) {
    //    buffer[y * SCREEN_WIDTH + x] = color;
    //}
     if (y >= 0 && y < SCREEN_WIDTH && x >= 0 && x < SCREEN_HEIGHT) {
        buffer[(SCREEN_WIDTH * SCREEN_HEIGHT) - ((SCREEN_HEIGHT - x) * SCREEN_WIDTH + y)] = color;
    }
}

void draw_line(color_t *buffer, int x0, int y0, int x1, int y1, color_t color) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;

    while (1) {
        draw_pixel(buffer, x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void draw_circle(color_t *buffer, int xc, int yc, int r, color_t color) {
    int x = r, y = 0;
    int err = 0;

    while (x >= y) {
        draw_pixel(buffer, xc + x, yc + y, color);
        draw_pixel(buffer, xc + y, yc + x, color);
        draw_pixel(buffer, xc - y, yc + x, color);
        draw_pixel(buffer, xc - x, yc + y, color);
        draw_pixel(buffer, xc - x, yc - y, color);
        draw_pixel(buffer, xc - y, yc - x, color);
        draw_pixel(buffer, xc + y, yc - x, color);
        draw_pixel(buffer, xc + x, yc - y, color);

        y += 1;
        if (err <= 0) {
            err += 2 * y + 1;
        }
        if (err > 0) {
            x -= 1;
            err -= 2 * x + 1;
        }
    }
}

void draw_hand(color_t *buffer, int xc, int yc, float angle, int length, color_t color) {
    int x1 = xc + length * cos(angle);
    int y1 = yc + length * sin(angle);
    draw_line(buffer, xc, yc, x1, y1, color);
}

void clear_buffer(color_t *buffer, color_t color) {
    for (int i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; i++) {
        buffer[i] = color;
    }
}

// Bitmapa fonty (například Arial 8x8)
static const uint8_t font8x8_basic[128][8] = {
    /* zde definujte fontu */
    // Pro demonstraci, přidáme některé znaky
 { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0000 (nul)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0001
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0002
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0003
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0004
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0005
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0006
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0007
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0008
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0009
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000A
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000B
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000C
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000D
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000E
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+000F
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0010
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0011
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0012
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0013
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0014
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0015
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0016
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0017
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0018
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0019
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001A
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001B
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001C
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001D
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001E
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+001F
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0020 (space)
    { 0x18, 0x3C, 0x3C, 0x18, 0x18, 0x00, 0x18, 0x00},   // U+0021 (!)
    { 0x36, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0022 (")
    { 0x36, 0x36, 0x7F, 0x36, 0x7F, 0x36, 0x36, 0x00},   // U+0023 (#)
    { 0x0C, 0x3E, 0x03, 0x1E, 0x30, 0x1F, 0x0C, 0x00},   // U+0024 ($)
    { 0x00, 0x63, 0x33, 0x18, 0x0C, 0x66, 0x63, 0x00},   // U+0025 (%)
    { 0x1C, 0x36, 0x1C, 0x6E, 0x3B, 0x33, 0x6E, 0x00},   // U+0026 (&)
    { 0x06, 0x06, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0027 (')
    { 0x18, 0x0C, 0x06, 0x06, 0x06, 0x0C, 0x18, 0x00},   // U+0028 (()
    { 0x06, 0x0C, 0x18, 0x18, 0x18, 0x0C, 0x06, 0x00},   // U+0029 ())
    { 0x00, 0x66, 0x3C, 0xFF, 0x3C, 0x66, 0x00, 0x00},   // U+002A (*)
    { 0x00, 0x0C, 0x0C, 0x3F, 0x0C, 0x0C, 0x00, 0x00},   // U+002B (+)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C, 0x06},   // U+002C (,)
    { 0x00, 0x00, 0x00, 0x3F, 0x00, 0x00, 0x00, 0x00},   // U+002D (-)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C, 0x00},   // U+002E (.)
    { 0x60, 0x30, 0x18, 0x0C, 0x06, 0x03, 0x01, 0x00},   // U+002F (/)
    { 0x3E, 0x63, 0x73, 0x7B, 0x6F, 0x67, 0x3E, 0x00},   // U+0030 (0)
    { 0x0C, 0x0E, 0x0C, 0x0C, 0x0C, 0x0C, 0x3F, 0x00},   // U+0031 (1)
    { 0x1E, 0x33, 0x30, 0x1C, 0x06, 0x33, 0x3F, 0x00},   // U+0032 (2)
    { 0x1E, 0x33, 0x30, 0x1C, 0x30, 0x33, 0x1E, 0x00},   // U+0033 (3)
    { 0x38, 0x3C, 0x36, 0x33, 0x7F, 0x30, 0x78, 0x00},   // U+0034 (4)
    { 0x3F, 0x03, 0x1F, 0x30, 0x30, 0x33, 0x1E, 0x00},   // U+0035 (5)
    { 0x1C, 0x06, 0x03, 0x1F, 0x33, 0x33, 0x1E, 0x00},   // U+0036 (6)
    { 0x3F, 0x33, 0x30, 0x18, 0x0C, 0x0C, 0x0C, 0x00},   // U+0037 (7)
    { 0x1E, 0x33, 0x33, 0x1E, 0x33, 0x33, 0x1E, 0x00},   // U+0038 (8)
    { 0x1E, 0x33, 0x33, 0x3E, 0x30, 0x18, 0x0E, 0x00},   // U+0039 (9)
    { 0x00, 0x0C, 0x0C, 0x00, 0x00, 0x0C, 0x0C, 0x00},   // U+003A (:)
    { 0x00, 0x0C, 0x0C, 0x00, 0x00, 0x0C, 0x0C, 0x06},   // U+003B (;)
    { 0x18, 0x0C, 0x06, 0x03, 0x06, 0x0C, 0x18, 0x00},   // U+003C (<)
    { 0x00, 0x00, 0x3F, 0x00, 0x00, 0x3F, 0x00, 0x00},   // U+003D (=)
    { 0x06, 0x0C, 0x18, 0x30, 0x18, 0x0C, 0x06, 0x00},   // U+003E (>)
    { 0x1E, 0x33, 0x30, 0x18, 0x0C, 0x00, 0x0C, 0x00},   // U+003F (?)
    { 0x3E, 0x63, 0x7B, 0x7B, 0x7B, 0x03, 0x1E, 0x00},   // U+0040 (@)
    { 0x0C, 0x1E, 0x33, 0x33, 0x3F, 0x33, 0x33, 0x00},   // U+0041 (A)
    { 0x3F, 0x66, 0x66, 0x3E, 0x66, 0x66, 0x3F, 0x00},   // U+0042 (B)
    { 0x3C, 0x66, 0x03, 0x03, 0x03, 0x66, 0x3C, 0x00},   // U+0043 (C)
    { 0x1F, 0x36, 0x66, 0x66, 0x66, 0x36, 0x1F, 0x00},   // U+0044 (D)
    { 0x7F, 0x46, 0x16, 0x1E, 0x16, 0x46, 0x7F, 0x00},   // U+0045 (E)
    { 0x7F, 0x46, 0x16, 0x1E, 0x16, 0x06, 0x0F, 0x00},   // U+0046 (F)
    { 0x3C, 0x66, 0x03, 0x03, 0x73, 0x66, 0x7C, 0x00},   // U+0047 (G)
    { 0x33, 0x33, 0x33, 0x3F, 0x33, 0x33, 0x33, 0x00},   // U+0048 (H)
    { 0x1E, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x1E, 0x00},   // U+0049 (I)
    { 0x78, 0x30, 0x30, 0x30, 0x33, 0x33, 0x1E, 0x00},   // U+004A (J)
    { 0x67, 0x66, 0x36, 0x1E, 0x36, 0x66, 0x67, 0x00},   // U+004B (K)
    { 0x0F, 0x06, 0x06, 0x06, 0x46, 0x66, 0x7F, 0x00},   // U+004C (L)
    { 0x63, 0x77, 0x7F, 0x7F, 0x6B, 0x63, 0x63, 0x00},   // U+004D (M)
    { 0x63, 0x67, 0x6F, 0x7B, 0x73, 0x63, 0x63, 0x00},   // U+004E (N)
    { 0x1C, 0x36, 0x63, 0x63, 0x63, 0x36, 0x1C, 0x00},   // U+004F (O)
    { 0x3F, 0x66, 0x66, 0x3E, 0x06, 0x06, 0x0F, 0x00},   // U+0050 (P)
    { 0x1E, 0x33, 0x33, 0x33, 0x3B, 0x1E, 0x38, 0x00},   // U+0051 (Q)
    { 0x3F, 0x66, 0x66, 0x3E, 0x36, 0x66, 0x67, 0x00},   // U+0052 (R)
    { 0x1E, 0x33, 0x07, 0x0E, 0x38, 0x33, 0x1E, 0x00},   // U+0053 (S)
    { 0x3F, 0x2D, 0x0C, 0x0C, 0x0C, 0x0C, 0x1E, 0x00},   // U+0054 (T)
    { 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x3F, 0x00},   // U+0055 (U)
    { 0x33, 0x33, 0x33, 0x33, 0x33, 0x1E, 0x0C, 0x00},   // U+0056 (V)
    { 0x63, 0x63, 0x63, 0x6B, 0x7F, 0x77, 0x63, 0x00},   // U+0057 (W)
    { 0x63, 0x63, 0x36, 0x1C, 0x1C, 0x36, 0x63, 0x00},   // U+0058 (X)
    { 0x33, 0x33, 0x33, 0x1E, 0x0C, 0x0C, 0x1E, 0x00},   // U+0059 (Y)
    { 0x7F, 0x63, 0x31, 0x18, 0x4C, 0x66, 0x7F, 0x00},   // U+005A (Z)
    { 0x1E, 0x06, 0x06, 0x06, 0x06, 0x06, 0x1E, 0x00},   // U+005B ([)
    { 0x03, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x40, 0x00},   // U+005C (\)
    { 0x1E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x1E, 0x00},   // U+005D (])
    { 0x08, 0x1C, 0x36, 0x63, 0x00, 0x00, 0x00, 0x00},   // U+005E (^)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF},   // U+005F (_)
    { 0x0C, 0x0C, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+0060 (`)
    { 0x00, 0x00, 0x1E, 0x30, 0x3E, 0x33, 0x6E, 0x00},   // U+0061 (a)
    { 0x07, 0x06, 0x06, 0x3E, 0x66, 0x66, 0x3B, 0x00},   // U+0062 (b)
    { 0x00, 0x00, 0x1E, 0x33, 0x03, 0x33, 0x1E, 0x00},   // U+0063 (c)
    { 0x38, 0x30, 0x30, 0x3e, 0x33, 0x33, 0x6E, 0x00},   // U+0064 (d)
    { 0x00, 0x00, 0x1E, 0x33, 0x3f, 0x03, 0x1E, 0x00},   // U+0065 (e)
    { 0x1C, 0x36, 0x06, 0x0f, 0x06, 0x06, 0x0F, 0x00},   // U+0066 (f)
    { 0x00, 0x00, 0x6E, 0x33, 0x33, 0x3E, 0x30, 0x1F},   // U+0067 (g)
    { 0x07, 0x06, 0x36, 0x6E, 0x66, 0x66, 0x67, 0x00},   // U+0068 (h)
    { 0x0C, 0x00, 0x0E, 0x0C, 0x0C, 0x0C, 0x1E, 0x00},   // U+0069 (i)
    { 0x30, 0x00, 0x30, 0x30, 0x30, 0x33, 0x33, 0x1E},   // U+006A (j)
    { 0x07, 0x06, 0x66, 0x36, 0x1E, 0x36, 0x67, 0x00},   // U+006B (k)
    { 0x0E, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x1E, 0x00},   // U+006C (l)
    { 0x00, 0x00, 0x33, 0x7F, 0x7F, 0x6B, 0x63, 0x00},   // U+006D (m)
    { 0x00, 0x00, 0x1F, 0x33, 0x33, 0x33, 0x33, 0x00},   // U+006E (n)
    { 0x00, 0x00, 0x1E, 0x33, 0x33, 0x33, 0x1E, 0x00},   // U+006F (o)
    { 0x00, 0x00, 0x3B, 0x66, 0x66, 0x3E, 0x06, 0x0F},   // U+0070 (p)
    { 0x00, 0x00, 0x6E, 0x33, 0x33, 0x3E, 0x30, 0x78},   // U+0071 (q)
    { 0x00, 0x00, 0x3B, 0x6E, 0x66, 0x06, 0x0F, 0x00},   // U+0072 (r)
    { 0x00, 0x00, 0x3E, 0x03, 0x1E, 0x30, 0x1F, 0x00},   // U+0073 (s)
    { 0x08, 0x0C, 0x3E, 0x0C, 0x0C, 0x2C, 0x18, 0x00},   // U+0074 (t)
    { 0x00, 0x00, 0x33, 0x33, 0x33, 0x33, 0x6E, 0x00},   // U+0075 (u)
    { 0x00, 0x00, 0x33, 0x33, 0x33, 0x1E, 0x0C, 0x00},   // U+0076 (v)
    { 0x00, 0x00, 0x63, 0x6B, 0x7F, 0x7F, 0x36, 0x00},   // U+0077 (w)
    { 0x00, 0x00, 0x63, 0x36, 0x1C, 0x36, 0x63, 0x00},   // U+0078 (x)
    { 0x00, 0x00, 0x33, 0x33, 0x33, 0x3E, 0x30, 0x1F},   // U+0079 (y)
    { 0x00, 0x00, 0x3F, 0x19, 0x0C, 0x26, 0x3F, 0x00},   // U+007A (z)
    { 0x38, 0x0C, 0x0C, 0x07, 0x0C, 0x0C, 0x38, 0x00},   // U+007B ({)
    { 0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x18, 0x00},   // U+007C (|)
    { 0x07, 0x0C, 0x0C, 0x38, 0x0C, 0x0C, 0x07, 0x00},   // U+007D (})
    { 0x6E, 0x3B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},   // U+007E (~)
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}    // U+007F
    // Definujte další znaky zde
};

// Segmentové definice pro zobrazení čísel
const uint16_t segments[12][5] = {
    {0B11111111, 0B11000011, 0B11000011, 0B11000011, 0B11111111}, // 0
    {0B11000000, 0B11000000, 0B11000000, 0B11000000, 0B11000000}, // 1
    {0B11111111, 0B00000011, 0B11111111, 0B11000000, 0B11111111}, // 2
    {0B11111111, 0B11000000, 0B11111111, 0B11000000, 0B11111111}, // 3
    {0B11000000, 0B11000000, 0B11111111, 0B11000011, 0B11000011}, // 4
    {0B11111111, 0B11000000, 0B11111111, 0B00000011, 0B11111111}, // 5
    {0B11111111, 0B11000011, 0B11111111, 0B00000011, 0B11111111}, // 6
    {0B11000000, 0B11000000, 0B11000000, 0B11000000, 0B11111111}, // 7
    {0B11111111, 0B11000011, 0B11111111, 0B11000011, 0B11111111}, // 8
    {0B11111111, 0B11000000, 0B11111111, 0B11000011, 0B11111111}, // 9
    {0B00000000, 0B00000000, 0B00111000, 0B00000000, 0B00111000},  // Dvojtečka 10
    {0B111111111111100, 
     0B100000000000111, 
     0B100000000000111, 
     0B100000000000111, 
     0B111111111111100}  // BaterkA 11
};

     // Pole názvů dnů v týdnu v češtině
      //  const char *days_of_week[] = {"Nedele", "Pondeli", "Utery", "Streda", "Ctvrtek", "Patek", "Sobota"};
    const char *days_of_week[] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};


void draw_char(color_t *buffer, int x, int y, char c, color_t color) {
    if (c < 0 || c >= 128) return; // Mimo rozsah podporovaných znaků
    for (int i = 0; i < 8; i++) {
        for (int j = 0; j < 8; j++) {
            if ((font8x8_basic[(int)c][j] >> i) & 1) {   // (int)c][i] >> j) & 1)
                draw_pixel(buffer, x + i, y + j, color); // Standardní orientace
            }
        }
    }
}

void draw_text_rotated(color_t *buffer, int x, int y, const char *text, color_t color) {
    while (*text) {
        draw_char(buffer, x, y, *text, color);
        y += 8; // Posun dolů místo doprava
        text++;
    }
}

void draw_text(color_t *buffer, int x, int y, const char *text, color_t color) {
    while (*text) {
        draw_char(buffer, x, y, *text, color);
        x += 8; // Posun doprava místo dolů
        text++;
    }
}

double get_available_space_mb(const char *path) {
    struct statvfs stat;

    if (statvfs(path, &stat) != 0) {
        perror("Chyba při volání statvfs");
        fflush(stderr);
        return -1;
    }

    // Výpočet dostupného místa v megabajtech
    double available_space_mb = (double)stat.f_bsize * stat.f_bavail / (1024 * 1024);
    return available_space_mb;
}


// Funkce pro vykreslení jednoho čísla na framebuffer
 void drawDigit(color_t *buffer,int x, int y, int digit) {

// Vykreslení jednotlivých segmentů čísla (otáčení o 90 stupňů)
for (int col = 4 ; col > -1; col--) {
    uint16_t segment = segments[digit][col]; // Získání segmentu pro danou číslici a sloupec
    for (int row = 0 ; row < 15 ; row++) {

        // Pokud je bit na řádku 'row' v segmentu nastaven (aktivní segment), vykreslit bílý pixel
        if (segment & (1 << row)) {
            for (int j = 0; j < 3; j++) {
                for (int i = 0; i < 3; i++) {     
           
 	        draw_pixel(buffer,  ( row + y) * 3  - j +3 ,  (x - col) * 3 - i, 0xFFFF); // Bílá barva pro aktivní segment SCREEN_HEIGHT - (col + y) * 3 - j
	
                }
            }
        } 
    }
  }
}

// Funkce pro zobrazení času na 7-segmentovém displeji
void displayTime(color_t *buffer,int hour, int minute, int sec) {
    int hour_tens = hour / 10;
    int hour_units = hour % 10;
    int minute_tens = minute / 10;
    int minute_units = minute % 10;
    int sec_tens = sec / 10;
    int sec_units = sec % 10;

    // Vykreslení času 
    
    int lh = 10; //90;
    int pd = 0;
    int pz = 5; //5;
    drawDigit(buffer, lh, pd + 0*pz, hour_tens);
    drawDigit(buffer, lh, pd + 2*pz, hour_units);
   // drawDigit(fb, lh, pd + 3*pz, 10); // Dvojtečka
    drawDigit(buffer, lh, pd + 6*pz, minute_tens);
    drawDigit(buffer, lh, pd + 8*pz, minute_units);
  //  drawDigit(fb, lh, pd + 8*pz, 10); // Dvojtečka
    drawDigit(buffer, lh, pd + 12*pz, sec_tens);
    drawDigit(buffer, lh, pd + 14*pz, sec_units);
    
    	
}

int _init() {

    printf("Start... Loader \n");
    fflush(stdout);
  
    FILE *filebat;
    int capacity;
    int voltage;
    int menu = 0;
    
    
    int fb_fd = open(FB_PATH, O_RDWR);
    if (fb_fd == -1) {
        perror("Error opening framebuffer device");
        return EXIT_FAILURE;
    }

    struct fb_var_screeninfo vinfo;
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo)) {
        perror("Error reading variable information");
        close(fb_fd);
        return EXIT_FAILURE;
    }

    color_t *fbp = (color_t *)mmap(0, SCREEN_WIDTH * SCREEN_HEIGHT * BPP, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if ((intptr_t)fbp == -1) {
        perror("Error mapping framebuffer device to memory");
        close(fb_fd);
        return EXIT_FAILURE;
    }

    color_t *buffer = (color_t *)malloc(SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
    if (!buffer) {
        perror("Error allocating memory for buffer");
        munmap(fbp, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
        close(fb_fd);
        return EXIT_FAILURE;
    }
//------------------------------------------------------------

            /*/klavesnice init
	    const char * name = "/dev/tty0";
	    FILE * filePointer = stdin;
	    int fileDescriptor;
	    struct timeval timeout;
	    struct termios term;
	    fd_set rdset;
	    int result, iCycle, nCycles = 10;
	    char c;

	    filePointer = filePointer = fopen( name , "r" ); 
	    if( !filePointer ) return fprintf( stderr, "failed to open %s", name ); 
	    fileDescriptor = fileno( filePointer );
	    setvbuf( filePointer, NULL, _IONBF, 0 );
	    term.c_lflag &= ~ICANON;
	    term.c_lflag &= ~ECHO;
	    tcsetattr( fileDescriptor, TCSANOW, &term );
        */ //keyinit konec
        
//------------------------------------------------------------
    struct termios term;
    int tty_fd = open(TTY_PATH, O_RDONLY | O_NONBLOCK);
    if (tty_fd == -1) {
        perror("Error opening TTY device");
        free(buffer);
        munmap(fbp, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
        close(fb_fd);
        return EXIT_FAILURE;
    }
    
    fd_set set;

    tcsetattr( tty_fd, TCSANOW, &term );
    
    struct timeval timeout;
    char key;
    int xc = SCREEN_HEIGHT / 2;
    int yc = SCREEN_WIDTH / 2;
    int r = SCREEN_HEIGHT / 2 - 10;
    color_t black = 0x0000;
    color_t white = 0xFFFF;
    color_t blue = 0x001F;  // Modrá pro sekundovou ručičku
    color_t red = 0xF800;   // Červená pro minutovou ručičku
    color_t yellow = 0xFFE0; // Žlutá pro hodinovou ručičku

    while (1) {
        time_t now = time(NULL);
        struct tm *t = localtime(&now);

        float sec_angle = t->tm_sec * 6 * M_PI / 180;
        float min_angle = t->tm_min * 6 * M_PI / 180 + t->tm_sec * 0.1 * M_PI / 180;
        float hour_angle = t->tm_hour * 30 * M_PI / 180 + t->tm_min * 0.5 * M_PI / 180;

        clear_buffer(buffer, black);
     if (menu == 0) {
	 int radius = SCREEN_WIDTH / 3;	

        draw_circle(buffer, xc, yc, r, white);
        draw_circle(buffer, xc, yc, r - 4, white); //vnitrni kruh hodin
            for (int i = 1; i <= 12; i++) {
	        double angle = (i - 3) * (M_PI / 6); // Posunutí ciferníku o -90 stupňů (pi/2 rad)
	        int x1 = xc + (radius - 10) * cos(angle);
	        int y1 = yc + (radius - 10) * sin(angle);
	        int xc1 = xc + (radius - 5) * cos(angle);
	        int yc1 = yc + (radius - 5) * sin(angle);
        //char number[2];
    //    sprintf(number, "%d", i);
    //    drawPixel(fb, x, y, RGB565(255, 255, 255));
    
      
    drawDigit(buffer, 30, 28, 1); 
    drawDigit(buffer, 30, 38, 2);
    drawDigit(buffer, 82, 36, 6);
    drawDigit(buffer, 56, 58, 3);
    drawDigit(buffer, 56, 13, 9);
    
    
        draw_line(buffer, x1, y1, xc1, yc1, 0xFFFF); // vnitrni carky po peti minutach
    }  
        
        draw_hand(buffer, xc, yc, sec_angle - M_PI / 2, r - 10, blue);
        draw_hand(buffer, xc, yc, min_angle - M_PI / 2, r - 20, red);
        draw_hand(buffer, xc, yc, hour_angle - M_PI / 2, r - 40, yellow);
}
        char time_str[9];
        snprintf(time_str, sizeof(time_str), "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec);
      //  draw_text(buffer, 10, 290, time_str, white); // Zobrazení času v horní části

       // Formátování řetězce s datem
       // Získání názvu dne v týdnu
        const char *day_of_week = days_of_week[t->tm_wday];
    
        char date_str[24]; // Dostatečně velké pole pro datum a den v týdnu
        snprintf(date_str, sizeof(date_str), "%02d. %02d. %04d - %s ", t->tm_mday, t->tm_mon + 1, t->tm_year + 1900, day_of_week);
        draw_text(buffer, 10, 280, date_str, white); // Zobrazení datumu v dolni části
        
        
        int hours =   t->tm_hour;
        int minutes = t->tm_min;
        int seconds = t->tm_sec;
        displayTime(buffer,hours, minutes, seconds);
         
//         ---------------------------
        
           // Otevření souboru pro čtení kapacity baterie

    FILE *filebat = fopen("/sys/class/power_supply/battery/capacity", "r");
    if (filebat == NULL) {
        perror("Chyba při otevírání souboru");
        return 1;
    }

    // Čtení obsahu souboru (kapacita baterie)
    char databat[1024];
    if (fgets(databat, sizeof(databat), filebat) == NULL) {
        perror("Chyba při čtení souboru");
        fclose(filebat);
        return 1;
    }

    // Zavření souboru
    fclose(filebat);


    		// Převedení načteného řetězce na číslo (kapacitu)
    		capacity = atoi(databat);
   		
                snprintf(date_str, sizeof(date_str), "Accu capacity: %02d %%", capacity);
    		draw_text(buffer, 10, 290, date_str, white); // Zobrazení betrky na radku 290
	//xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx
	
	                         // Otevření souboru pro čtení
   			 filebat = fopen("/sys/class/power_supply/battery/voltage_now", "r");
    				if (filebat == NULL) {
        				perror("Chyba při otevírání souboru");
        			return 1;
    				}
  

    // Čtení obsahu souboru (napeti baterie)

		    if (fgets(databat, sizeof(databat), filebat) == NULL) {
        		perror("Chyba při čtení souboru");
		        fclose(filebat);
		        return 1;
		    }

    // Zavření souboru
    fclose(filebat);
    		// Převedení načteného řetězce na číslo (napeti)
    		voltage = atoi(databat); 
    		 
                snprintf(date_str, sizeof(date_str), "Battery voltage %02d mV", voltage/1000);
    		draw_text(buffer, 10, 300, date_str, white); // Zobrazení betrky na radku300
        
        // ----------------------------------------
        
        	 // Otevření souboru pro čtení
   			 filebat = fopen("/sys/class/power_supply/battery/status", "r");
    				if (filebat == NULL) {
        				perror("Chyba při otevírání souboru");
        			return 1;
    				}
  

    // Čtení obsahu souboru (status baterie)

		    if (fgets(databat, sizeof(databat), filebat) == NULL) {
        		perror("Chyba při čtení souboru");
		        fclose(filebat);
		        return 1;
		    }

    // Zavření souboru
    fclose(filebat);

                snprintf(date_str, sizeof(date_str), "Status: %s", databat);
    		draw_text(buffer, 10, 310, date_str, white); // Zobrazení statusu 
    		if (menu == 1) {
    		draw_text(buffer, 10, 100, "Hacked PAX S920",  red); // Zobrazení navodu ;
    		draw_text(buffer, 10, 110,  " Press (1) to clock", white);  ;
    		draw_text(buffer, 10, 120,  " (2) PacMan", white);  ;
		draw_text(buffer, 10, 130,  " (3) ZX Spectrum ", white);  ;
		draw_text(buffer, 10, 140,  " (4) BadApple video ", white);  ;
		draw_text(buffer, 10, 150,  " (5) GBC Tetris", white);  ;
                draw_text(buffer, 10, 160,  " (6) emulator PMI-80", white);  ;
		draw_text(buffer, 10, 170,  " (7) some Pictures", white);  ;
		draw_text(buffer, 10, 180,  " (8) classic DOOM", white);  ;
		draw_text(buffer, 10, 190,  " (9) TELNET server", white);  ;
    		draw_text(buffer, 10, 200,  " (F) Rust DEMO ...", white);  ;
    		
    			
  		draw_text(buffer, 10, 230,  " (0) end of game ...", white);  ;
    		
    		
    		
   	    double available_space;

		available_space = get_available_space_mb("/data");
		draw_text(buffer, 10, 240,  "Free space ...", white);  ;
    		snprintf(date_str, sizeof(date_str), "/data: %.2f MB" , available_space);
    		draw_text(buffer, 10, 250, date_str, white); // Zobrazení dostupn0ho mista na /data
    		available_space = get_available_space_mb("/tmp");
    		snprintf(date_str, sizeof(date_str), "/tmp:  %.2f MB" , available_space);
    		draw_text(buffer, 10, 260, date_str, white); // Zobrazení dostupn0ho mista na /tmp
    		
    		}
        
        // ----------------------------------------
        

        FD_ZERO(&set);
        FD_SET(tty_fd, &set);

        timeout.tv_sec = 0;
        timeout.tv_usec = 20 ; // 1000;
        
        int rv = select(tty_fd + 1, &set, NULL, NULL, &timeout);
        if (rv == -1) {
            perror("select");
            break;
        } else if (rv > 0 && FD_ISSET(tty_fd, &set)) {
            read(tty_fd, &key, 1);
            
             printf("VHB_KEY: %s\n", &key); // Změňte na vaši funkci pro vykreslení textu
             printf("VHB_ASC: %d\n", key); // Změňte na vaši funkci pro vykreslení textu
             fflush(stdout);

            if (key == '0') break;
            if (key == '1' ) menu = 0; // Konec zobrazení navodu ;
            if (key == '2' ) {  
        

			    pid_t pid;
   			    int status;
			    int ret;
//-----------------------------------copy wav.so ------------------------------------------------------------- 
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/playwav.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------prehraj wav ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    //--------------pust Loader-----------------------------------------------------
			    
			    
					    printf("Konec... fork\n");
		    fflush(stdout);
  
		     printf("Start... execl  Loader (je to script) vcetne kopirovani \n");

			  execl ("/data/app/MAINAPP/Loader", "Loader", "", (char *)0);
			  fflush(stdout);
    		   }
//==================================================================================== 4.. BadApple
          if (key == '4' ) {  
        

			    pid_t pid;
   			    int status;
			    int ret;
//-----------------------------------copy wav.so ------------------------------------------------------------- 
			    printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/BadApple.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------prehraj wav ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    //--------------pust Loader-----------------------------------------------------
			    
			    
					    printf("Konec... fork\n");
		    fflush(stdout);
  
		     printf("Start... execl  Loader (je to script) vcetne kopirovani \n");

			  execl ("/data/app/MAINAPP/Loader", "Loader", "", (char *)0);
			  fflush(stdout);
    		   }
 //==================================================================================== 5.. Gameboy Tetris
    		         if (key == '5' ) {  
        

			    pid_t pid;
   			    int status;
			    int ret;
//-----------------------------------copy wav.so ------------------------------------------------------------- 
			    printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/PAXGBC.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------prehraj wav ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    //--------------pust Loader-----------------------------------------------------
			    
			    
					    printf("Konec... fork\n");
		    fflush(stdout);
  
		     printf("Start... execl  Loader (je to script) vcetne kopirovani \n");

			  execl ("/data/app/MAINAPP/Loader", "Loader", "", (char *)0);
			  fflush(stdout);
    		   }
//==================================================================================== 6.. PMI Emulator
    		         if (key == '6' ) {  
        

			    pid_t pid;
   			    int status;
			    int ret;
//-----------------------------------copy wav.so ------------------------------------------------------------- 
			    printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/PMI80.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------prehraj wav ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    //--------------pust Loader-----------------------------------------------------
			    
			    
					    printf("Konec... fork\n");
		    fflush(stdout);
  
		     printf("Start... execl  Loader (je to script) vcetne kopirovani \n");

			  execl ("/data/app/MAINAPP/Loader", "Loader", "", (char *)0);
			  fflush(stdout);
    		   }
//====================================================================================konec
                           if (key == '[' ) {  // rust zajac 
        

			    pid_t pid;
   			    int status;
			    int ret;
//-----------------------------------copy rust zajac.so ------------------------------------------------------------- 
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/rustload.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------prehraj wav ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    //--------------pust Loader-----------------------------------------------------
			    
			    
					    printf("Konec... fork\n");
		    fflush(stdout);
  
		     printf("Start... execl  Loader (je to script) vcetne kopirovani \n");

			  execl ("/data/app/MAINAPP/Loader", "Loader", "", (char *)0);
			  fflush(stdout);
    		   }
//==================================================================================== 7.. Prehliadac BMP
    		         if (key == '7' ) {  //FUNC key puvodne 7
        

			    pid_t pid;
   			    int status;
			    int ret;
		
//-----------------------------------copy PrehliadacBMP.so ------------------------------------------------------------- 
			    printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/BMPview.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------prehraj BMPview ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    //--------------pust Loader-----------------------------------------------------
			    
			    
					    printf("Konec... fork\n");
		    fflush(stdout);
  
		     printf("Start... execl  Loader (je to script) vcetne kopirovani \n");

			  execl ("/data/app/MAINAPP/Loader", "Loader", "", (char *)0);
			  fflush(stdout);
    		   }
//====================================================================================
//==================================================================================== 8.. DOOM
    		         if (key == '8' ) {
    		          
        

			    pid_t pid;
   			    int status;
			    int ret;
 
//-----------------------------------copy MSOFT.so ------------------------------------------------------------- 
			    printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/microsfot.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------prehraj MSOFT ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
		        
                          
//-----------------------------------copy DOOM.so ------------------------------------------------------------- 
			    printf("Start... forkCopyDOOM \n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/DOOM.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------prehraj DOOM ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv L (puvodni prejmenovany Loader)\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění exec
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    //--------------pust Loader-----------------------------------------------------
			    
			    
					    printf("Konec... DOOM fork\n");
		    fflush(stdout);
  
		     printf("Start... execl  Loader (je to script) vcetne kopirovani \n");

			  execl ("/data/app/MAINAPP/Loader", "Loader", "", (char *)0);
			  fflush(stdout);
    		   }
//====================================================================================
//==================================================================================== 9.. Telnet
    		         if (key == '9' ) {  
        

			    pid_t pid;
   			    int status;
			    int ret;
//-----------------------------------copy wav.so ------------------------------------------------------------- 
			    printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/telnet.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------prehraj wav ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    //--------------pust Loader-----------------------------------------------------
			    
			    
					    printf("Konec... fork\n");
		    fflush(stdout);
  
		     printf("Start... execl  Loader (je to script) vcetne kopirovani \n");

			  execl ("/data/app/MAINAPP/Loader", "Loader", "", (char *)0);
			  fflush(stdout);
    		   }
//====================================================================================    		       		   
    		   if (key == '3' ) {  
        

			    pid_t pid;
   			    int status;
			    int ret;
//-----------------------------------copy zx.so ------------------------------------------------------------- 
			    printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl("/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/bin/cp", "/data/app/MAINAPP/lib/zxemu.so", "/data/app/MAINAPP/lib/libosal.so", NULL);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    
			    //-------------------pust zx ------------------------------------------------
			     printf("Start... fork\n");
			    fflush(stdout);

			    pid = fork();
    					if (pid == -1) {
				        perror("Chyba při volání fork");
				        return 1;
			    } else if (pid == 0) {
				        // Potomek
				        printf("Start... execv CP\n");
				        fflush(stdout);

				        execl ("/data/app/MAINAPP/L", "L", "", (char *)0);

        		// Pokud se program dostane sem, došlo k chybě při spuštění cp
		        perror("Chyba při spouštění cp pomocí execv");
		        printf("Konec... execv CP\n");
		        fflush(stdout);
		        exit(1);
			    } else {
		        // Rodič
		        waitpid(pid, &status, 0);
		        printf("Potomek skončil s návratovým kódem: %d\n", WEXITSTATUS(status));
			    }
			    //--------------pust Loader-----------------------------------------------------
			    
			    
					    printf("Konec... fork\n");
		    fflush(stdout);
  
		     printf("Start... execl  Loader (je to script) vcetne kopirovani \n");

			  execl ("/data/app/MAINAPP/Loader", "Loader", "", (char *)0);
			  fflush(stdout);
    		   }
            if (key == 10 ) menu = 1; // Zobrazení navodu ;
            if (key == 13 ) menu = 1; // Zobrazení navodu ;

        }
        
        
        memcpy(fbp, buffer, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);

        
    }
    
    
    

    free(buffer);
    munmap(fbp, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
    close(tty_fd);
    close(fb_fd);
    return 0;
}

