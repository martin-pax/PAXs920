// -----------------------------------------------------------------------------
// PAX S920 – Hodiny + launcher + 4stránkové menu
// Vstup:   /dev/tty0 (neblokující)
// Výstup:  /dev/fb   (320x240 RGB565, displej "nastojato")
// Entry:   _init() (místo main())
// -----------------------------------------------------------------------------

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
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <linux/input.h>
#include <sys/socket.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define FB_PATH      "/dev/fb"
#define TTY_PATH     "/dev/tty0"

#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#define BPP           2      // bytes per pixel (RGB565)

#define CP_PATH       "/data/app/MAINAPP/bin/cp"
#define LIB_DIR       "/data/app/MAINAPP/lib"
#define LIB_OSAL_PATH "/data/app/MAINAPP/lib/libosal.so"
#define LOADER_PATH   "/data/app/MAINAPP/Loader"
#define L_PATH        "/data/app/MAINAPP/L"

typedef unsigned short color_t;
    color_t blue   = 0x001F;
    color_t red    = 0xF800;
    color_t yellow = 0xFFE0;
    color_t black = 0x0000;
    color_t white = 0xFFFF;

// 8x8 font – původní tabulka
static const uint8_t font8x8_basic[128][8] = {
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, // 00
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, // 01
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, // 10
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, // 1F
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, // space
    { 0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00 }, // !
    { 0x36,0x36,0x00,0x00,0x00,0x00,0x00,0x00 }, // "
    { 0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00 }, // #
    { 0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00 }, // $
    { 0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00 }, // %
    { 0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00 }, // &
    { 0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00 }, // '
    { 0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00 }, // (
    { 0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00 }, // )
    { 0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00 }, // *
    { 0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00 }, // +
    { 0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06 }, // ,
    { 0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00 }, // -
    { 0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00 }, // .
    { 0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00 }, // /
    { 0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00 }, // 0
    { 0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00 }, // 1
    { 0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00 }, // 2
    { 0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00 }, // 3
    { 0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00 }, // 4
    { 0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00 }, // 5
    { 0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00 }, // 6
    { 0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00 }, // 7
    { 0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00 }, // 8
    { 0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00 }, // 9
    { 0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00 }, // :
    { 0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06 }, // ;
    { 0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00 }, // <
    { 0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00 }, // =
    { 0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00 }, // >
    { 0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00 }, // ?
    { 0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00 }, // @
    { 0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00 }, // A
    { 0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00 }, // B
    { 0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00 }, // C
    { 0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00 }, // D
    { 0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0x00 }, // E
    { 0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0x00 }, // F
    { 0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00 }, // G
    { 0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00 }, // H
    { 0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00 }, // I
    { 0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00 }, // J
    { 0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00 }, // K
    { 0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0x00 }, // L
    { 0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00 }, // M
    { 0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00 }, // N
    { 0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00 }, // O
    { 0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0x00 }, // P
    { 0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00 }, // Q
    { 0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00 }, // R
    { 0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00 }, // S
    { 0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00 }, // T
    { 0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00 }, // U
    { 0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00 }, // V
    { 0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00 }, // W
    { 0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00 }, // X
    { 0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00 }, // Y
    { 0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00 }, // Z
    { 0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0x00 }, // [
    { 0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00 }, // backslash
    { 0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0x00 }, // ]
    { 0x08,0x1C,0x36,0x63,0x00,0x00,0x00,0x00 }, // ^
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF }, // _
    { 0x0C,0x0C,0x18,0x00,0x00,0x00,0x00,0x00 }, // `
    { 0x00,0x00,0x1E,0x30,0x3E,0x33,0x6E,0x00 }, // a
    { 0x07,0x06,0x06,0x3E,0x66,0x66,0x3B,0x00 }, // b
    { 0x00,0x00,0x1E,0x33,0x03,0x33,0x1E,0x00 }, // c
    { 0x38,0x30,0x30,0x3E,0x33,0x33,0x6E,0x00 }, // d
    { 0x00,0x00,0x1E,0x33,0x3F,0x03,0x1E,0x00 }, // e
    { 0x1C,0x36,0x06,0x0F,0x06,0x06,0x0F,0x00 }, // f
    { 0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x1F }, // g
    { 0x07,0x06,0x36,0x6E,0x66,0x66,0x67,0x00 }, // h
    { 0x0C,0x00,0x0E,0x0C,0x0C,0x0C,0x1E,0x00 }, // i
    { 0x30,0x00,0x30,0x30,0x30,0x33,0x33,0x1E }, // j
    { 0x07,0x06,0x66,0x36,0x1E,0x36,0x67,0x00 }, // k
    { 0x0E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00 }, // l
    { 0x00,0x00,0x33,0x7F,0x7F,0x6B,0x63,0x00 }, // m
    { 0x00,0x00,0x1F,0x33,0x33,0x33,0x33,0x00 }, // n
    { 0x00,0x00,0x1E,0x33,0x33,0x33,0x1E,0x00 }, // o
    { 0x00,0x00,0x3B,0x66,0x66,0x3E,0x06,0x0F }, // p
    { 0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x78 }, // q
    { 0x00,0x00,0x3B,0x6E,0x66,0x06,0x0F,0x00 }, // r
    { 0x00,0x00,0x3E,0x03,0x1E,0x30,0x1F,0x00 }, // s
    { 0x08,0x0C,0x3E,0x0C,0x0C,0x2C,0x18,0x00 }, // t
    { 0x00,0x00,0x33,0x33,0x33,0x33,0x6E,0x00 }, // u
    { 0x00,0x00,0x33,0x33,0x33,0x1E,0x0C,0x00 }, // v
    { 0x00,0x00,0x63,0x6B,0x7F,0x7F,0x36,0x00 }, // w
    { 0x00,0x00,0x63,0x36,0x1C,0x36,0x63,0x00 }, // x
    { 0x00,0x00,0x33,0x33,0x33,0x3E,0x30,0x1F }, // y
    { 0x00,0x00,0x3F,0x19,0x0C,0x26,0x3F,0x00 }, // z
    { 0x38,0x0C,0x0C,0x07,0x0C,0x0C,0x38,0x00 }, // {
    { 0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00 }, // |
    { 0x07,0x0C,0x0C,0x38,0x0C,0x0C,0x07,0x00 }, // }
    { 0x6E,0x3B,0x00,0x00,0x00,0x00,0x00,0x00 }, // ~
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }  // 7F
};

const uint16_t segments[12][5] = {
    {0B11111111,0B11000011,0B11000011,0B11000011,0B11111111}, // 0
    {0B11000000,0B11000000,0B11000000,0B11000000,0B11000000}, // 1
    {0B11111111,0B00000011,0B11111111,0B11000000,0B11111111}, // 2
    {0B11111111,0B11000000,0B11111111,0B11000000,0B11111111}, // 3
    {0B11000000,0B11000000,0B11111111,0B11000011,0B11000011}, // 4
    {0B11111111,0B11000000,0B11111111,0B00000011,0B11111111}, // 5
    {0B11111111,0B11000011,0B11111111,0B00000011,0B11111111}, // 6
    {0B11000000,0B11000000,0B11000000,0B11000000,0B11111111}, // 7
    {0B11111111,0B11000011,0B11111111,0B11000011,0B11111111}, // 8
    {0B11111111,0B11000000,0B11111111,0B11000011,0B11111111}, // 9
    {0B00000000,0B00000000,0B00111000,0B00000000,0B00111000}, // :
    {0B111111111111100,
     0B100000000000111,
     0B100000000000111,
     0B100000000000111,
     0B111111111111100}                                  // baterka
};

const char *days_of_week[] = {
    "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"
};

typedef struct {
    int  capacity_percent;
    int  voltage_raw;
    char status[128];
    int  valid_capacity;
    int  valid_voltage;
    int  valid_status;
} BatteryInfo;

// -----------------------------------------------------------------------------
// Grafika – orientace "nastojato" beze změn
// -----------------------------------------------------------------------------
void draw_pixel(color_t *buffer, int x, int y, color_t color) {
    if (y >= 0 && y < SCREEN_WIDTH && x >= 0 && x < SCREEN_HEIGHT) {
        buffer[(SCREEN_WIDTH * SCREEN_HEIGHT) -
               ((SCREEN_HEIGHT - x) * SCREEN_WIDTH + y)] = color;
    }
}

void draw_line(color_t *buffer,int x0,int y0,int x1,int y1,color_t color) {
    int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy, e2;

    for (;;) {
        draw_pixel(buffer,x0,y0,color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void draw_circle(color_t *buffer,int xc,int yc,int r,color_t color) {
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
        y++;
        if (err <= 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err -= 2 * x + 1;
        }
    }
}

void draw_hand(color_t *buffer,int xc,int yc,float angle,int length,color_t color) {
    int x1 = xc + (int)(length * cosf(angle));
    int y1 = yc + (int)(length * sinf(angle));
    draw_line(buffer, xc, yc, x1, y1, color);
}

void clear_buffer(color_t *buffer, color_t color) {
    int pixels = SCREEN_WIDTH * SCREEN_HEIGHT;
    for (int i = 0; i < pixels; i++) buffer[i] = color;
}

// -----------------------------------------------------------------------------
// Text / font
// -----------------------------------------------------------------------------
void draw_char(color_t *buffer,int x,int y,char c,color_t color) {
    unsigned char uc = (unsigned char)c;
    if (uc == 0 || uc >= 128) return;
    const uint8_t *glyph = font8x8_basic[uc - 1];

    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            if ((glyph[col] >> row) & 1) {
                draw_pixel(buffer, x + row, y + col, color);
            }
        }
    }
}

void draw_text(color_t *buffer,int x,int y,const char *text,color_t color) {
    while (*text) {
        draw_char(buffer,x,y,*text,color);
        x += 8;
        text++;
    }
}

// -----------------------------------------------------------------------------
// 7-seg čas
// -----------------------------------------------------------------------------
void drawDigitC(color_t *buffer,int x,int y,int digit,color_t color) {
    if (digit < 0 || digit > 11) return;
    for (int col = 4; col >= 0; col--) {
        uint16_t segment = segments[digit][col];
        for (int row = 0; row < 15; row++) {
            if (segment & (1 << row)) {
                for (int j = 0; j < 3; j++) {
                    for (int i = 0; i < 3; i++) {
                        draw_pixel(
                            buffer,
                            (row + y) * 3 - j + 3,
                            (x   - col) * 3 - i,
                            color
                        );
                    }
                }
            }
        }
    }
}

void drawDigit(color_t *buffer,int x,int y,int digit) {
    drawDigitC(buffer,x,y,digit,0xFFFF);
}

void displayTime(color_t *buffer,int hour,int minute,int sec,color_t color) {
    int h10 = hour / 10;
    int h1  = hour % 10;
    int m10 = minute / 10;
    int m1  = minute % 10;
    int s10 = sec / 10;
    int s1  = sec % 10;

    int lh = 10;
    int pd = 0;
    int pz = 5;

    drawDigitC(buffer, lh, pd +  0*pz, h10, color);
    drawDigitC(buffer, lh, pd +  2*pz, h1,  color);
    drawDigitC(buffer, lh, pd +  6*pz, m10, color);
    drawDigitC(buffer, lh, pd +  8*pz, m1,  color);
    drawDigitC(buffer, lh, pd + 12*pz, s10, color);
    drawDigitC(buffer, lh, pd + 14*pz, s1,  color);
}

// -----------------------------------------------------------------------------
// Baterka + FS
// -----------------------------------------------------------------------------
static int read_line_from_file(const char *path,char *buf,size_t bufsize) {
    FILE *f = fopen(path,"r");
    if (!f) {
        perror("Chyba při otevírání souboru");
        fflush(stderr);
        return -1;
    }
    if (!fgets(buf,(int)bufsize,f)) {
        perror("Chyba při čtení souboru");
        fflush(stderr);
        fclose(f);
        return -1;
    }
    fclose(f);
    size_t len = strlen(buf);
    if (len > 0 && (buf[len-1] == '\n' || buf[len-1] == '\r')) {
        buf[len-1] = '\0';
    }
    return 0;
}

double get_available_space_mb(const char *path) {
    struct statvfs stat;
    if (statvfs(path,&stat) != 0) {
        perror("Chyba při volání statvfs");
        fflush(stderr);
        return -1.0;
    }
    return (double)stat.f_bsize * stat.f_bavail / (1024.0 * 1024.0);
}

int read_battery_info(BatteryInfo *info) {
    if (!info) return -1;
    memset(info,0,sizeof(*info));
    char buf[256];

    if (read_line_from_file("/sys/class/power_supply/battery/capacity",buf,sizeof(buf)) == 0) {
        info->capacity_percent = atoi(buf);
        info->valid_capacity   = 1;
    }
    if (read_line_from_file("/sys/class/power_supply/battery/voltage_now",buf,sizeof(buf)) == 0) {
        info->voltage_raw   = atoi(buf);
        info->valid_voltage = 1;
    }
    if (read_line_from_file("/sys/class/power_supply/battery/status",buf,sizeof(buf)) == 0) {
        strncpy(info->status,buf,sizeof(info->status)-1);
        info->status[sizeof(info->status)-1] = '\0';
        info->valid_status = 1;
    }
    return (info->valid_capacity || info->valid_voltage || info->valid_status) ? 0 : -1;
}

// IP adresa: prvni IPv4 rozhrani krome loopbacku (wlan0, dock tap-eth ...), jinak 0.0.0.0
static void get_ip_text(char *out,int n) {
    snprintf(out,n,"0.0.0.0");
    int fd = socket(AF_INET,SOCK_DGRAM,0);
    if (fd < 0) return;
    struct ifreq ifr[8];
    struct ifconf ifc;
    ifc.ifc_len = sizeof(ifr);
    ifc.ifc_req = ifr;
    if (ioctl(fd,SIOCGIFCONF,&ifc) == 0) {
        int cnt = ifc.ifc_len / (int)sizeof(struct ifreq);
        for (int i = 0; i < cnt; i++) {
            struct sockaddr_in *sa = (struct sockaddr_in *)&ifr[i].ifr_addr;
            if (sa->sin_family != AF_INET) continue;
            unsigned a = ntohl(sa->sin_addr.s_addr);
            if ((a >> 24) == 127 || a == 0) continue;
            snprintf(out,n,"%u.%u.%u.%u",a >> 24,(a >> 16) & 255,(a >> 8) & 255,a & 255);
            break;
        }
    }
    close(fd);
}

// pripojene vstupy: BT (pax_hid_host -> /tmp/btinput.state) a OTG (USB v /proc/bus/input/devices)
// bity: 1 klavesnice, 2 mys, 4 gamepad
static int bt_alive(void) {
    char buf[32];
    if (read_line_from_file("/tmp/bthid.pid",buf,sizeof(buf)) != 0) return 0;
    int pid = atoi(buf);
    if (pid <= 0) return 0;
    snprintf(buf,sizeof(buf),"/proc/%d/stat",pid);
    return access(buf,F_OK) == 0;
}
static int bt_devices(void) {
    if (!bt_alive()) return 0;
    FILE *f = fopen("/tmp/btinput.state","rb");
    if (!f) return 0;
    uint32_t h[3] = {0,0,0};
    int ok = fread(h,sizeof(h),1,f) == 1;
    fclose(f);
    if (!ok || h[0] != 0x4E495442u) return 0;
    return (int)(h[2] & 7);
}
static int otg_devices(void) {
    FILE *f = fopen("/proc/bus/input/devices","r");
    if (!f) return 0;
    char line[256];
    int res = 0, usb = 0, kbd = 0, mouse = 0, joy = 0;
    unsigned long ev = 0;
    for (;;) {
        char *r = fgets(line,sizeof(line),f);
        if (!r || line[0] == '\n') {                 // konec bloku jednoho zarizeni
            if (usb) {
                if (mouse) res |= 2;
                else if (joy) res |= 4;
                else if (kbd && (ev & 0x20000)) res |= 1;   // klavesnice ma LED (Caps Lock)
            }
            usb = kbd = mouse = joy = 0; ev = 0;
            if (!r) break;
            continue;
        }
        if (line[0] == 'I' && strstr(line,"Bus=0003")) usb = 1;
        if (line[0] == 'H') {
            if (strstr(line,"kbd")) kbd = 1;
            if (strstr(line,"mouse")) mouse = 1;
            if (strstr(line,"js")) joy = 1;
        }
        if (line[0] == 'B' && strncmp(line,"B: EV=",6) == 0) ev = strtoul(line + 6,NULL,16);
    }
    fclose(f);
    return res;
}
static void dev_words(char *out,int n,const char *pre,int m) {
    snprintf(out,n,"%s%s%s%s",pre,(m & 1) ? " key" : "",(m & 2) ? " mouse" : "",(m & 4) ? " pad" : "");
}
static void dev_short(char *out,int n,const char *pre,int m) {
    snprintf(out,n,"%s:%s%s%s",pre,(m & 1) ? "K" : "",(m & 2) ? ((m & 1) ? "+M" : "M") : "",
             (m & 4) ? ((m & 3) ? "+P" : "P") : "");
}

void draw_battery_info(color_t *buffer,int x,int base_y,color_t color,const BatteryInfo *bat) {
    char line[64], dev[64], a[32], b[32];
    const int maxc = (240 - 2 * x) / 8;             // znaku na radek (font 8 px)

    // vstupy a IP zjistujeme jen 1x za 2 s
    static time_t t_dev = 0;
    static int bt = 0, otg = 0;
    static char ip[20] = "0.0.0.0";
    time_t now = time(NULL);
    if (now - t_dev >= 2 || now < t_dev) {
        t_dev = now;
        bt = bt_devices();
        otg = otg_devices();
        get_ip_text(ip,sizeof(ip));
    }

    // 1. radek: "Accu 99%" + vpravo pripojene vstupy
    int l1 = 0;
    if (bat->valid_capacity) l1 = snprintf(line,sizeof(line),"Accu %d%%",bat->capacity_percent);
    else line[0] = 0;
    dev[0] = 0;
    a[0] = b[0] = 0;
    if (bt)  dev_words(a,sizeof(a),"BT",bt);
    if (otg) dev_words(b,sizeof(b),"OTG",otg);
    snprintf(dev,sizeof(dev),"%s%s%s",a,(bt && otg) ? " " : "",b);
    if (l1 + 1 + (int)strlen(dev) > maxc) {         // nevejde se -> zkratky BT:K+M OTG:M
        a[0] = b[0] = 0;
        if (bt)  dev_short(a,sizeof(a),"BT",bt);
        if (otg) dev_short(b,sizeof(b),"OTG",otg);
        snprintf(dev,sizeof(dev),"%s%s%s",a,(bt && otg) ? " " : "",b);
    }
    draw_text(buffer,x,base_y,line,color);
    if (dev[0]) draw_text(buffer,x + (maxc - (int)strlen(dev)) * 8,base_y,dev,color);

    // 2. radek: "Battery 4.1V" + vpravo IP adresa
    if (bat->valid_voltage) {
        int mv = bat->voltage_raw / 1000;
        snprintf(line,sizeof(line),"Battery %d.%dV",mv / 1000,(mv % 1000) / 100);
    } else line[0] = 0;
    draw_text(buffer,x,base_y + 10,line,color);
    draw_text(buffer,x + (maxc - (int)strlen(ip)) * 8,base_y + 10,ip,color);

    if (bat->valid_status) {
        snprintf(line,sizeof(line),"Status: %s",bat->status);
        draw_text(buffer,x,base_y + 20,line,color);
    }
}

// -----------------------------------------------------------------------------
// Framebuffer + klávesnice
// -----------------------------------------------------------------------------
color_t *fb_init(int *out_fd) {
    int fb_fd = open(FB_PATH,O_RDWR);
    if (fb_fd == -1) {
        perror("Error opening framebuffer device");
        fflush(stderr);
        return NULL;
    }
    struct fb_var_screeninfo vinfo;
    if (ioctl(fb_fd,FBIOGET_VSCREENINFO,&vinfo) < 0) {
        perror("Error reading variable information");
        fflush(stderr);
        close(fb_fd);
        return NULL;
    }
    (void)vinfo;

    size_t fb_size = SCREEN_WIDTH * SCREEN_HEIGHT * BPP;
    color_t *fbp = (color_t *)mmap(0,fb_size,PROT_READ|PROT_WRITE,MAP_SHARED,fb_fd,0);
    if (fbp == MAP_FAILED) {
        perror("Error mapping framebuffer device to memory");
        fflush(stderr);
        close(fb_fd);
        return NULL;
    }
    if (out_fd) *out_fd = fb_fd;
    return fbp;
}

void fb_close(color_t *fbp,int fb_fd) {
    if (fbp) munmap(fbp,SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
    if (fb_fd >= 0) close(fb_fd);
}

static int g_tty_fd = -1;   // pro kbd_flush() volany z launcheru

int kbd_init(void) {
    int tty_fd = open(TTY_PATH,O_RDONLY | O_NONBLOCK);
    if (tty_fd == -1) {
        perror("Error opening TTY device");
        fflush(stderr);
        return -1;
    }
    struct termios term;
    if (tcgetattr(tty_fd,&term) == 0) {
        term.c_lflag &= ~(ICANON | ECHO);
        tcsetattr(tty_fd,TCSANOW,&term);
    }
    g_tty_fd = tty_fd;
    // Hned po otevreni zahodit vse, co zbylo ve fronte z predchozi aplikace.
    // (po navratu z appky nas Loader spousti znovu jako cerstvy proces, takze
    //  flush musi byt tady, ne az v launcheru – ten se po execl Loader nevrati)
    tcflush(tty_fd,TCIFLUSH);
    { char b[64]; while (read(tty_fd,b,sizeof(b)) > 0) {} }
    return tty_fd;
}

void kbd_close(int tty_fd) {
    if (tty_fd >= 0) close(tty_fd);
    if (tty_fd == g_tty_fd) g_tty_fd = -1;
}

// Vymaze vsechny nahromadene klavesy z fronty (po navratu z aplikace).
void kbd_flush(void) {
    if (g_tty_fd < 0) return;
    tcflush(g_tty_fd,TCIFLUSH);           // zahodi vstupni frontu terminalu
    char buf[64];
    while (read(g_tty_fd,buf,sizeof(buf)) > 0) { /* dojezd O_NONBLOCK bufferu */ }
}

int kbd_read_char(int tty_fd,char *out_char) {
    if (tty_fd < 0 || !out_char) return -1;
    fd_set set;
    struct timeval timeout;

    FD_ZERO(&set);
    FD_SET(tty_fd,&set);
    timeout.tv_sec  = 0;
    timeout.tv_usec = 20000;

    int rv = select(tty_fd+1,&set,NULL,NULL,&timeout);
    if (rv == -1) {
        perror("select");
        fflush(stderr);
        return -1;
    } else if (rv > 0 && FD_ISSET(tty_fd,&set)) {
        ssize_t r = read(tty_fd,out_char,1);
        if (r == 1) return 1;
    }
    return 0;
}

// -----------------------------------------------------------------------------
// Launcher modulů
// -----------------------------------------------------------------------------
static int copy_module_to_libosal(const char *module_name) {
    char src[256];
    snprintf(src,sizeof(src),"%s/%s",LIB_DIR,module_name);

    printf("Start... fork (copy %s)\n",module_name);
    fflush(stdout);

    pid_t pid = fork();
    if (pid == -1) {
        perror("Chyba při volání fork");
        fflush(stderr);
        return -1;
    } else if (pid == 0) {
        printf("Start... execv CP (%s -> %s)\n",src,LIB_OSAL_PATH);
        fflush(stdout);
        execl(CP_PATH,CP_PATH,src,LIB_OSAL_PATH,(char *)0);
        perror("Chyba při spouštění cp pomocí execv");
        printf("Konec... execv CP (chyba)\n");
        fflush(stdout);
        _exit(1);
    } else {
        int status = 0;
        waitpid(pid,&status,0);
        printf("Potomek (cp %s) skončil s návratovým kódem: %d\n",
               module_name,WEXITSTATUS(status));
        fflush(stdout);
    }
    return 0;
}

static void run_L_and_Loader(void) {
    pid_t pid;
    int status;

    printf("Start... fork (L)\n");
    fflush(stdout);
    pid = fork();
    if (pid == -1) {
        perror("Chyba při volání fork");
        fflush(stderr);
        _exit(1);
    } else if (pid == 0) {
        printf("Start... execv L (puvodni prejmenovany Loader)\n");
        fflush(stdout);
        execl(L_PATH,"L","",(char *)0);
        perror("Chyba při spouštění L pomocí execv");
        printf("Konec... execv L (chyba)\n");
        fflush(stdout);
        _exit(1);
    } else {
        waitpid(pid,&status,0);
        printf("Potomek (L) skončil s návratovým kódem: %d\n",WEXITSTATUS(status));
        fflush(stdout);
    }

    printf("Konec... fork\n");
    fflush(stdout);
    printf("Start... execl Loader (je to script) vcetne kopirovani\n");
    fflush(stdout);
    execl(LOADER_PATH,"Loader","",(char *)0);
    perror("Chyba při spouštění Loader pomocí execl");
    fflush(stderr);
    _exit(1);
}

void launch_single_module(const char *module_name) {
// ... (původní implementace) ...
    if (copy_module_to_libosal(module_name) == 0) {
        run_L_and_Loader();
    }
    kbd_flush();   // po navratu z aplikace zahodit nahromadene klavesy
    printf("launch_single_module(%s) – chyba, Loader se nespustil.\n",module_name);
    fflush(stdout);
}

static void run_L(void) {
// ... (původní implementace) ...
    pid_t pid;
    int status;

    printf("Start... fork (L)\n");
    fflush(stdout);
    pid = fork();
    if (pid == -1) {
        perror("Chyba při volání fork");
        fflush(stderr);
        _exit(1);
    } else if (pid == 0) {
        printf("Start... execv L (puvodni prejmenovany Loader)\n");
        fflush(stdout);
        execl(L_PATH,"L","",(char *)0);
        perror("Chyba při spouštění L pomocí execv");
        printf("Konec... execv L (chyba)\n");
        fflush(stdout);
        _exit(1);
    } else {
        waitpid(pid,&status,0);
        printf("Potomek (L) skončil s návratovým kódem: %d\n",WEXITSTATUS(status));
        fflush(stdout);
    }
}

void launch_L_module(const char *module_name) {
// ... (původní implementace) ...
    if (copy_module_to_libosal(module_name) == 0) {
        run_L();
    }
    kbd_flush();   // po navratu z aplikace zahodit nahromadene klavesy
    printf("launch_single_module(%s) – chyba, Loader se nespustil.\n",module_name);
    fflush(stdout);
}


// -----------------------------------------------------------------------------
// Hodiny + datum
// -----------------------------------------------------------------------------
void draw_clock_face(color_t *buffer,int xc,int yc,int r,color_t color) {
    int radius = SCREEN_WIDTH / 3;
    draw_circle(buffer,xc,yc,r,color);
    draw_circle(buffer,xc,yc,r-4,color);

    for (int i = 1; i <= 12; i++) {
        double angle = (i - 3) * (M_PI / 6.0);
        int x1 = xc + (int)((radius - 10) * cos(angle));
        int y1 = yc + (int)((radius - 10) * sin(angle));
        int x2 = xc + (int)((radius - 5)  * cos(angle));
        int y2 = yc + (int)((radius - 5)  * sin(angle));
        draw_line(buffer,x1,y1,x2,y2,color);
    }

    drawDigit(buffer,30,28,1);
    drawDigit(buffer,30,38,2);
    drawDigit(buffer,82,36,6);
    drawDigit(buffer,56,58,3);
    drawDigit(buffer,56,13,9);
}

void draw_clock_hands(color_t *buffer,int xc,int yc,int r,const struct tm *t) {


    float sec_angle  = (float)t->tm_sec * 6.0f * (float)M_PI / 180.0f;
    float min_angle  = (float)t->tm_min * 6.0f * (float)M_PI / 180.0f
                     + (float)t->tm_sec * 0.1f * (float)M_PI / 180.0f;
    float hour_angle = (float)t->tm_hour * 30.0f * (float)M_PI / 180.0f
                     + (float)t->tm_min  * 0.5f * (float)M_PI / 180.0f;

    draw_hand(buffer,xc,yc,sec_angle  - (float)M_PI/2.0f,r-10,blue);
    draw_hand(buffer,xc,yc,min_angle  - (float)M_PI/2.0f,r-20,red);
    draw_hand(buffer,xc,yc,hour_angle - (float)M_PI/2.0f,r-40,yellow);
}

void draw_date_line(color_t *buffer,int x,int y,const struct tm *t,color_t color) {
    char date_str[64];
    const char *dow = days_of_week[t->tm_wday];
    snprintf(date_str,sizeof(date_str),"%02d. %02d. %04d - %s",
             t->tm_mday,t->tm_mon+1,t->tm_year+1900,dow);
    draw_text(buffer,x,y,date_str,color);
}

// -----------------------------------------------------------------------------
// Uvodni obrazovka – rucickove hodiny "Grand Complication" na bilem pozadi
// Staticky cifernik je predrenderovany v dial_bg.h (gen_dial.py), za behu se
// kresli jen vyhlazene rucicky, faze mesice a ukazatele (1x za sekundu).
// Souradnice: logicke (x 0..239, y 0..319), Q8 = 1/256 px, stred pixelu x+0.5
// -----------------------------------------------------------------------------
#include "dial_bg.h"

// a = 0..256
static inline void blend_px(color_t *buf,int x,int y,int r,int g,int b,int a) {
    if (a <= 0 || x < 0 || x >= SCREEN_HEIGHT || y < 0 || y >= SCREEN_WIDTH) return;
    int idx = x * SCREEN_WIDTH - y;              // stejne mapovani jako draw_pixel
    if (idx < 0) return;
    color_t c = buf[idx];
    if (a < 256) {
        int dr = (c >> 8) & 0xF8, dg = (c >> 3) & 0xFC, db = (c << 3) & 0xF8;
        r = dr + (((r - dr) * a) >> 8);
        g = dg + (((g - dg) * a) >> 8);
        b = db + (((b - db) * a) >> 8);
    }
    buf[idx] = (color_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

static void blit_dial_bg(color_t *buf) {
    for (int y = 0; y < DIAL_H; y++) {
        int sy = y + DIAL_Y0;
        for (int x = 1; x < DIAL_W; x++)          // x=0 je mimo buffer (viz draw_pixel)
            buf[x * SCREEN_WIDTH - sy] = dial_bg[y][x];
    }
}

// profil rucicky: polosirka (Q8) pro t = -tail .. len po 1 px
#define HAND_MAXN 128
typedef struct {
    int16_t w[HAND_MAXN];
    int tail, len, wmax;
} hand_prof_t;

static hand_prof_t hp_hour, hp_min, hp_sec, hp_sub, hp_fan;
static hand_prof_t pp_hour, pp_min, pp_hour_l, pp_min_l, pp_sec, pp_sec_tip, pp_sub;   // pilot
static hand_prof_t gp_hour, gp_min, gp_hour_l, gp_min_l, gp_sec, gp_gmt, gp_gmt_l;    // GMT
static hand_prof_t np_hour, np_min, np_sec;                                             // nocni
static int hp_ready = 0;

// listova (feuille) rucicka s kratkym zaoblenym koncem
static void prof_leaf(hand_prof_t *p,int len,int tail,float wmax,float tailw) {
    p->len = len; p->tail = tail; p->wmax = (int)(wmax * 256.0f);
    for (int i = 0; i <= tail + len && i < HAND_MAXN; i++) {
        float t = (float)(i - tail), w;
        if (t < 0) {
            float q = -t / (float)tail;
            w = tailw * sqrtf(1.0f - q * q);
        } else {
            float x = t / (float)len;
            w = wmax * sinf((float)M_PI * x * sqrtf(sqrtf(x)));   // x^1.25
            if (x < 0.85f && w < 0.75f) w = 0.75f;      // stopka u stredu
        }
        p->w[i] = (int16_t)(w * 256.0f);
    }
}

// tenka jehla (vterinova)
static void prof_needle(hand_prof_t *p,int len,int tail,float w0) {
    p->len = len; p->tail = tail; p->wmax = (int)(w0 * 256.0f);
    for (int i = 0; i <= tail + len && i < HAND_MAXN; i++) {
        float t = (float)(i - tail), w = w0;
        if (t > len * 0.8f) w = w0 * (len - t) / (len * 0.2f) + 0.15f;
        p->w[i] = (int16_t)(w * 256.0f);
    }
}

// vterinovka: plynule zuzovani od stredu ke spicce (w0 -> w1), zaobleny konec,
// ocasek (tail) zuzeny k protizavazi
static void prof_sec(hand_prof_t *p,int len,int tail,float w0,float w1) {
    p->len = len; p->tail = tail; p->wmax = (int)(w0 * 256.0f) + 128;
    for (int i = 0; i <= tail + len && i < HAND_MAXN; i++) {
        float t = (float)(i - tail), w;
        if (t < 0) w = w0 * 0.85f + (w0 * 0.35f) * (-t / (float)tail);       // ocasek mirne sili
        else {
            float x = t / (float)len;
            w = w0 + (w1 - w0) * x;
            if (t > len - 1.5f) w *= (len - t) / 1.5f;                       // zakulaceni spicky
        }
        p->w[i] = (int16_t)(w * 256.0f);
    }
}
// mec (pilot): rychle na plnou sirku, rovne, posledni ctvrtina do spicky
static void prof_sword(hand_prof_t *p,int len,int tail,float wmax,float tailw) {
    p->len = len; p->tail = tail; p->wmax = (int)(wmax * 256.0f);
    for (int i = 0; i <= tail + len && i < HAND_MAXN; i++) {
        float t = (float)(i - tail), w;
        if (t < 0) w = tailw;
        else {
            float x = t / (float)len;
            if (x < 0.12f) w = tailw + (wmax - tailw) * x / 0.12f;
            else if (x < 0.74f) w = wmax * (1.0f - 0.10f * (x - 0.12f));
            else w = wmax * 0.94f * (1.0f - x) / 0.26f;
        }
        p->w[i] = (int16_t)(w * 256.0f);
    }
}
// rovna tyc s kulatym koncem
static void prof_baton(hand_prof_t *p,int len,int tail,float w,float tailw) {
    p->len = len; p->tail = tail; p->wmax = (int)(w * 256.0f);
    for (int i = 0; i <= tail + len && i < HAND_MAXN; i++) {
        float t = (float)(i - tail), ww = (t < 0) ? tailw : w;
        float e = (float)len - w - t;
        if (e < 0) { float q = -e / w; ww = (q < 1.0f) ? w * sqrtf(1.0f - q * q) : 0.0f; }
        p->w[i] = (int16_t)(ww * 256.0f);
    }
}
// vnitrek profilu (lume vypln): src zuzeny o inset px, jen pro t v <t0, t1>
static void prof_inset(hand_prof_t *dst,const hand_prof_t *src,float inset,int t0,int t1) {
    *dst = *src;
    for (int i = 0; i <= src->tail + src->len && i < HAND_MAXN; i++) {
        int t = i - src->tail;
        int w = src->w[i] - (int)(inset * 256.0f);
        dst->w[i] = (int16_t)((t < t0 || t > t1 || w < 0) ? 0 : w);
    }
}
// GMT rucicka: tenka tyc + trojuhelnikova sipka na konci
static void prof_gmt(hand_prof_t *p,int len,int tail,float w,float aw,int alen) {
    p->len = len; p->tail = tail; p->wmax = (int)(aw * 256.0f);
    for (int i = 0; i <= tail + len && i < HAND_MAXN; i++) {
        float t = (float)(i - tail), ww = w;
        if (t > len - alen) ww = aw * (len - t) / (float)alen;              // sipka: siroka u zakladny
        if (t > len - alen && t < len - alen + 1.0f) ww = aw;
        p->w[i] = (int16_t)(ww * 256.0f);
    }
}

static void hands_init(void) {
    if (hp_ready) return;
    prof_leaf  (&hp_hour, 50, 10, 4.2f, 1.6f);
    prof_leaf  (&hp_min,  82, 12, 3.6f, 1.4f);
    prof_sec   (&hp_sec,  86, 24, 0.95f, 0.30f);
    // pilot: mece s lume vyplni, vterinovka s cervenou spickou
    prof_sword (&pp_hour, 42,  9, 3.3f, 1.4f);
    prof_sword (&pp_min,  66, 11, 2.9f, 1.3f);
    prof_inset (&pp_hour_l, &pp_hour, 0.95f, 8, 36);
    prof_inset (&pp_min_l,  &pp_min,  0.95f, 10, 57);
    prof_sec   (&pp_sec,  77, 19, 0.85f, 0.32f);
    prof_inset (&pp_sec_tip, &pp_sec, -0.05f, 58, 77);
    prof_sec   (&pp_sub,  14,  3, 0.70f, 0.30f);
    // GMT: tyce s lume, zlata vterinovka s lume bodem, GMT sipka na lunetu
    prof_baton (&gp_hour, 26,  6, 1.9f, 1.3f);
    prof_baton (&gp_min,  50,  8, 1.8f, 1.3f);
    prof_inset (&gp_hour_l, &gp_hour, 0.85f, 7, 24);
    prof_inset (&gp_min_l,  &gp_min,  0.85f, 9, 48);
    prof_sec   (&gp_sec,  56, 15, 0.80f, 0.35f);
    prof_gmt   (&gp_gmt,  69,  0, 0.65f, 3.6f, 11);
    prof_inset (&gp_gmt_l, &gp_gmt, 0.9f, 59, 69);
    // nocni: tenke tyce, tenka cervena vterinovka
    prof_baton (&np_hour, 58, 10, 1.7f, 1.2f);
    prof_baton (&np_min,  90, 12, 1.2f, 1.0f);
    prof_sec   (&np_sec,  98, 20, 0.55f, 0.30f);
    prof_leaf  (&hp_sub,  19,  4, 1.8f, 0.9f);
    prof_leaf  (&hp_fan,  18,  3, 1.6f, 0.9f);
    hp_ready = 1;
}

// rucicka: (cx,cy) Q8, uhel ve stupnich po smeru hodin od 12,
// c1/c2 = barva leve/prave fazety, alpha 0..256, soft = sirka hrany v Q8
static void draw_aa_hand(color_t *buf,int cx,int cy,float ang_deg,const hand_prof_t *hp,
                      const uint8_t *c1,const uint8_t *c2,int alpha,int soft) {
    float a = ang_deg * (float)M_PI / 180.0f;
    int ux = (int)(sinf(a) * 16384.0f);
    int uy = (int)(-cosf(a) * 16384.0f);
    int n  = hp->tail + hp->len;

    int x0q = cx - ((hp->tail * ux) >> 6), y0q = cy - ((hp->tail * uy) >> 6);
    int x1q = cx + ((hp->len  * ux) >> 6), y1q = cy + ((hp->len  * uy) >> 6);
    int m   = hp->wmax + soft + 256;
    int bx0 = ((x0q < x1q ? x0q : x1q) - m) >> 8, bx1 = ((x0q > x1q ? x0q : x1q) + m) >> 8;
    int by0 = ((y0q < y1q ? y0q : y1q) - m) >> 8, by1 = ((y0q > y1q ? y0q : y1q) + m) >> 8;
    int invs = 65536 / soft;

    for (int y = by0; y <= by1; y++) {
        int dy = (y << 8) + 128 - cy;
        for (int x = bx0; x <= bx1; x++) {
            int dx = (x << 8) + 128 - cx;
            int t  = (dx * ux + dy * uy) >> 14;          // podel osy, Q8
            int cr = (dx * uy - dy * ux) >> 14;          // napric, Q8
            int ti = (t >> 8) + hp->tail;
            if (ti < 0 || ti >= n) continue;
            int w0 = hp->w[ti], w1 = hp->w[ti + 1];
            int w  = w0 + (((w1 - w0) * (t & 255)) >> 8);
            int cov = (((w - (cr < 0 ? -cr : cr)) * invs) >> 8) + 128;
            if (cov <= 0) continue;
            if (cov > 256) cov = 256;
            const uint8_t *c = (cr > 0) ? c1 : c2;
            blend_px(buf, x, y, c[0], c[1], c[2], (cov * alpha) >> 8);
        }
    }
}

static void draw_disc(color_t *buf,int cx,int cy,int rq,const uint8_t *c,int alpha) {
    int bx0 = (cx - rq) >> 8, bx1 = (cx + rq) >> 8;
    int by0 = (cy - rq) >> 8, by1 = (cy + rq) >> 8;
    for (int y = by0 - 1; y <= by1 + 1; y++) {
        float dy = ((y << 8) + 128 - cy) / 256.0f;
        for (int x = bx0 - 1; x <= bx1 + 1; x++) {
            float dx = ((x << 8) + 128 - cx) / 256.0f;
            int cov = (int)((rq / 256.0f - sqrtf(dx * dx + dy * dy)) * 256.0f) + 128;
            if (cov <= 0) continue;
            if (cov > 256) cov = 256;
            blend_px(buf, x, y, c[0], c[1], c[2], (cov * alpha) >> 8);
        }
    }
}

// mezikruzi (protizavazi "lizatko", lume prstenec)
static void draw_ring(color_t *buf,int cx,int cy,int ro,int ri,const uint8_t *c,int alpha) {
    int bx0 = (cx - ro) >> 8, bx1 = (cx + ro) >> 8;
    int by0 = (cy - ro) >> 8, by1 = (cy + ro) >> 8;
    for (int y = by0 - 1; y <= by1 + 1; y++) {
        float dy = ((y << 8) + 128 - cy) / 256.0f;
        for (int x = bx0 - 1; x <= bx1 + 1; x++) {
            float dx = ((x << 8) + 128 - cx) / 256.0f;
            float d = sqrtf(dx * dx + dy * dy);
            int co = (int)((ro / 256.0f - d) * 256.0f) + 128;
            int ci = (int)((d - ri / 256.0f) * 256.0f) + 128;
            if (co > 256) co = 256;
            if (ci > 256) ci = 256;
            int cov = co < ci ? co : ci;
            if (cov <= 0) continue;
            blend_px(buf, x, y, c[0], c[1], c[2], (cov * alpha) >> 8);
        }
    }
}
// bod ve vzdalenosti len px od (cx,cy) Q8 pod uhlem ang (po smeru hodin od 12)
static void pt_on(int cx,int cy,float ang_deg,float len,int *x,int *y) {
    float a = ang_deg * (float)M_PI / 180.0f;
    *x = cx + (int)(sinf(a) * len * 256.0f);
    *y = cy - (int)(cosf(a) * len * 256.0f);
}

// faze mesice 0..1 (0 = nov, 0.5 = uplnek)
static float moon_phase(time_t now) {
    double days = (double)(now - 947182440) / 86400.0;   // nov 6.1.2000 18:14 UTC
    double p = days / 29.530588853;
    p -= (double)(long)p;
    if (p < 0) p += 1.0;
    return (float)p;
}

static void draw_moon(color_t *buf,float phase) {
    static const uint8_t gold[3] = {242, 202, 112};
    static const uint8_t dark[3] = { 48,  58, 108};
    float k  = cosf(2.0f * (float)M_PI * phase);
    float mr = MOON_R / 256.0f;
    for (int my = 0; my < MOONM_H; my++) {
        for (int mx = 0; mx < MOONM_W; mx++) {
            int m = moon_mask[my][mx];
            if (!m) continue;
            int x = MOONM_X + mx, y = MOONM_Y + my;
            int lit = 0, unl = 0;
            for (int sy = 0; sy < 4; sy++) {
                float v = ((y + (sy + 0.5f) / 4.0f) - MOON_Y / 256.0f) / mr;
                for (int sx = 0; sx < 4; sx++) {
                    float u = ((x + (sx + 0.5f) / 4.0f) - MOON_X / 256.0f) / mr;
                    if (u * u + v * v > 1.0f) continue;
                    float e = sqrtf(1.0f - v * v);
                    int on = (phase < 0.5f) ? (u > k * e) : (u < -k * e);
                    if (on) lit++; else unl++;
                }
            }
            if (unl) blend_px(buf, x, y, dark[0], dark[1], dark[2], (unl * m) >> 4);
            if (lit) blend_px(buf, x, y, gold[0], gold[1], gold[2], (lit * m) >> 4);
        }
    }
}

static float g_frac = 0.0f;   // zlomek sekundy (plynuly chod vterinovky po 1/8 s)

static void draw_home_screen(color_t *buf,const struct tm *t,time_t now,const BatteryInfo *bat) {
    static const uint8_t ink_l[3]  = { 92,  86,  90};   // svetlejsi fazeta
    static const uint8_t ink_d[3]  = { 16,  14,  16};   // tmava fazeta
    static const uint8_t blue_l[3] = { 52,  82, 170};   // modrena ocel
    static const uint8_t blue_d[3] = { 22,  40, 110};
    static const uint8_t shd[3]    = { 70,  35,  20};   // stin na lososovem cifniku
    static const uint8_t steel[3]  = {200, 204, 210};
    static const uint8_t hub[3]    = { 30,  28,  30};

    hands_init();
    blit_dial_bg(buf);
    draw_moon(buf, moon_phase(now));

    float sec  = (float)t->tm_sec + g_frac;
    float minf = (float)t->tm_min + sec / 60.0f;
    float hrf  = (float)(t->tm_hour % 12) + minf / 60.0f;

    // subdialy + vejire (nizko nad cifernikem -> maly stin)
    float a24  = ((float)t->tm_hour + minf / 60.0f) * 15.0f;
    float adat = (float)(t->tm_mday - 1) * 360.0f / 31.0f;
    int   pct  = (bat && bat->valid_capacity) ? bat->capacity_percent : 0;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    float abat = FANL_A0 + (FANL_A1 - FANL_A0) * pct / 100.0f;
    float adow = FANR_A0 + FANR_STEP * ((t->tm_wday + 6) % 7);

    struct { int x, y; float a; const hand_prof_t *p; } sub[4] = {
        { SUBT_X, SUBT_Y, a24,  &hp_sub },
        { SUBB_X, SUBB_Y, adat, &hp_sub },
        { FANL_X, FANL_Y, abat, &hp_fan },
        { FANR_X, FANR_Y, adow, &hp_fan },
    };
    for (int i = 0; i < 4; i++)
        draw_aa_hand(buf, sub[i].x + 160, sub[i].y + 230, sub[i].a, sub[i].p, shd, shd, 70, 512);
    for (int i = 0; i < 4; i++) {
        draw_aa_hand(buf, sub[i].x, sub[i].y, sub[i].a, sub[i].p, ink_l, ink_d, 256, 256);
        draw_disc(buf, sub[i].x, sub[i].y, 400, hub, 256);
    }

    // hlavni rucicky: stin, rucicka (hodinova, minutova, vterinova)
    draw_aa_hand(buf, CLK_X + 384, CLK_Y + 640, hrf * 30.0f, &hp_hour, shd, shd, 80, 768);
    draw_aa_hand(buf, CLK_X, CLK_Y, hrf * 30.0f, &hp_hour, ink_l, ink_d, 256, 256);
    draw_aa_hand(buf, CLK_X + 512, CLK_Y + 768, minf * 6.0f, &hp_min, shd, shd, 80, 768);
    draw_aa_hand(buf, CLK_X, CLK_Y, minf * 6.0f, &hp_min, ink_l, ink_d, 256, 256);
    draw_disc(buf, CLK_X, CLK_Y, 1150, hub, 256);

    // vterinovka: modrena ocel, zuzena jehla, protizavazi = Breguetuv prstenec
    float as = sec * 6.0f;
    int cwx, cwy;
    pt_on(CLK_X, CLK_Y, as + 180.0f, 17.0f, &cwx, &cwy);
    draw_aa_hand(buf, CLK_X + 640, CLK_Y + 900, as, &hp_sec, shd, shd, 64, 700);
    draw_ring(buf, cwx + 640, cwy + 900, 900, 420, shd, 56);
    draw_aa_hand(buf, CLK_X, CLK_Y, as, &hp_sec, blue_l, blue_d, 256, 200);
    draw_ring(buf, cwx, cwy, 860, 430, blue_d, 256);
    draw_ring(buf, cwx - 50, cwy - 50, 760, 560, blue_l, 120);           // odlesk na prstenci
    draw_disc(buf, CLK_X, CLK_Y, 760, blue_d, 256);
    draw_disc(buf, CLK_X, CLK_Y, 420, steel, 256);                       // lesteny cep
    draw_disc(buf, CLK_X - 70, CLK_Y - 70, 180, (const uint8_t[]){255,255,255}, 200);
}

// -----------------------------------------------------------------------------
// Dalsi ciferniky (gen_pilot.py, gen_gmt.py) – stejny princip: predrenderovane
// pozadi + za behu ruciky a text v okenkach (alfa masky z generatoru)
// -----------------------------------------------------------------------------
#include "dial_pilot.h"
#include "dial_pilotb.h"
#include "dial_gmt.h"
#include "dial_night.h"
#include "dial_nightr.h"

static void blit_bg(color_t *buf,const uint16_t *bg,int y0,int h) {
    for (int y = 0; y < h; y++) {
        int sy = y + y0;
        const uint16_t *row = bg + y * 240;
        for (int x = 1; x < 240; x++) buf[x * SCREEN_WIDTH - sy] = row[x];
    }
}
// maska ze sady (px + tabulka offset,w,h) vycentrovana na (cx,cy), barva rgb
static void blit_glyph(color_t *buf,const uint8_t *px,const uint16_t (*tab)[3],int i,
                       int cx,int cy,int r,int g,int b) {
    int w = tab[i][1], h = tab[i][2];
    const uint8_t *m = px + tab[i][0];
    int x0 = cx - w / 2, y0 = cy - h / 2;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int a = m[y * w + x];
            if (a) blend_px(buf, x0 + x, y0 + y, r, g, b, a + (a >> 7));
        }
}

// pilotni chronograf (cerny / modry cifernik)
static void draw_pilot(color_t *buf,const struct tm *t,const BatteryInfo *bat,int blue) {
    static const uint8_t st_l[3] = {236, 238, 242}, st_d[3] = {150, 152, 160};   // lestena ocel
    static const uint8_t lume[3] = {238, 222, 188}, lume_d[3] = {214, 196, 160};
    static const uint8_t red[3]  = {226,  32,  28};
    static const uint8_t wh_l[3] = {245, 245, 245}, wh_d[3] = {190, 190, 196};
    static const uint8_t shd[3]  = {0, 0, 0};
    hands_init();
    if (blue) {
        blit_bg(buf, &pilotb_bg[0][0], PILOTB_Y0, PILOTB_H);
        blit_glyph(buf, pilotb_day_px, pilotb_day, t->tm_wday, PILOTB_DAY_X, PILOTB_WIN_Y, 240, 240, 240);
        blit_glyph(buf, pilotb_date_px, pilotb_date, t->tm_mday - 1, PILOTB_DATE_X, PILOTB_WIN_Y, 240, 240, 240);
    } else {
        blit_bg(buf, &pilot_bg[0][0], PILOT_Y0, PILOT_H);
        blit_glyph(buf, pilot_day_px, pilot_day, t->tm_wday, PILOT_DAY_X, PILOT_WIN_Y, 240, 240, 240);
        blit_glyph(buf, pilot_date_px, pilot_date, t->tm_mday - 1, PILOT_DATE_X, PILOT_WIN_Y, 240, 240, 240);
    }
    float sec  = (float)t->tm_sec + g_frac;
    float minf = (float)t->tm_min + sec / 60.0f;
    float hrf  = (float)(t->tm_hour % 12) + minf / 60.0f;
    int pct = (bat && bat->valid_capacity) ? bat->capacity_percent : 0;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    int m = t->tm_mon + 1;
    struct { int x, y; float a; } sub[3] = {
        { PILOT_SUBT_X, PILOT_SUBT_Y, ((float)t->tm_hour + minf / 60.0f) * 15.0f },      // 24 h
        { PILOT_SUBL_X, PILOT_SUBL_Y, 225.0f + pct * 2.7f },                             // baterie
        { PILOT_SUBB_X, PILOT_SUBB_Y, (m % 12) * 30.0f + (t->tm_mday - 1) * 30.0f / 31.0f }, // mesic
    };
    for (int i = 0; i < 3; i++) {
        draw_aa_hand(buf, sub[i].x + 200, sub[i].y + 300, sub[i].a, &pp_sub, shd, shd, 90, 512);
        draw_aa_hand(buf, sub[i].x, sub[i].y, sub[i].a, &pp_sub, wh_l, wh_d, 256, 220);
        draw_disc(buf, sub[i].x, sub[i].y, 420, wh_d, 256);
        draw_disc(buf, sub[i].x - 40, sub[i].y - 40, 160, wh_l, 220);
    }
    // hodinova + minutova: ocelovy ramecek, lume vypln
    draw_aa_hand(buf, PILOT_CLK_X + 450, PILOT_CLK_Y + 700, hrf * 30.0f, &pp_hour, shd, shd, 110, 768);
    draw_aa_hand(buf, PILOT_CLK_X, PILOT_CLK_Y, hrf * 30.0f, &pp_hour, st_l, st_d, 256, 256);
    draw_aa_hand(buf, PILOT_CLK_X, PILOT_CLK_Y, hrf * 30.0f, &pp_hour_l, lume, lume_d, 256, 256);
    draw_aa_hand(buf, PILOT_CLK_X + 550, PILOT_CLK_Y + 820, minf * 6.0f, &pp_min, shd, shd, 110, 768);
    draw_aa_hand(buf, PILOT_CLK_X, PILOT_CLK_Y, minf * 6.0f, &pp_min, st_l, st_d, 256, 256);
    draw_aa_hand(buf, PILOT_CLK_X, PILOT_CLK_Y, minf * 6.0f, &pp_min_l, lume, lume_d, 256, 256);
    draw_disc(buf, PILOT_CLK_X, PILOT_CLK_Y, 900, st_d, 256);
    // vterinovka: ocelova jehla, cervena spicka, protizavazi na ocasku
    float as = sec * 6.0f;
    int cwx, cwy;
    pt_on(PILOT_CLK_X, PILOT_CLK_Y, as + 180.0f, 15.0f, &cwx, &cwy);
    draw_aa_hand(buf, PILOT_CLK_X + 650, PILOT_CLK_Y + 950, as, &pp_sec, shd, shd, 100, 700);
    draw_disc(buf, cwx + 650, cwy + 950, 640, shd, 90);
    draw_aa_hand(buf, PILOT_CLK_X, PILOT_CLK_Y, as, &pp_sec, st_l, st_d, 256, 200);
    draw_aa_hand(buf, PILOT_CLK_X, PILOT_CLK_Y, as, &pp_sec_tip, red, red, 256, 200);
    draw_disc(buf, cwx, cwy, 600, st_d, 256);
    draw_disc(buf, cwx - 60, cwy - 60, 280, st_l, 200);
    draw_disc(buf, PILOT_CLK_X, PILOT_CLK_Y, 640, st_l, 256);
    draw_disc(buf, PILOT_CLK_X, PILOT_CLK_Y, 300, st_d, 256);
}

// Kernel drzi mistni cas -> posun SEC (+1 h) / SELC (+2 h) pro dany mistni cas.
// SELC: od posledni nedele v breznu 2:00 do posledni nedele v rijnu 3:00.
static int cet_offset_sec(const struct tm *w) {
    int m = w->tm_mon + 1, dst;
    if (m < 3 || m > 10) dst = 0;
    else if (m > 3 && m < 10) dst = 1;
    else {
        int wd31 = (w->tm_wday + (31 - w->tm_mday)) % 7;   // den v tydnu 31.
        int lastsun = 31 - wd31;                            // posledni nedele
        if (m == 3) dst = w->tm_mday > lastsun || (w->tm_mday == lastsun && w->tm_hour >= 2);
        else        dst = w->tm_mday < lastsun || (w->tm_mday == lastsun && w->tm_hour < 3);
    }
    return dst ? 7200 : 3600;
}

// GMT: zlate ruciky, GMT sipka ukazuje UTC na 24h lunete
static void draw_gmt(color_t *buf,const struct tm *t,time_t now) {
    static const uint8_t au_l[3] = {246, 214, 130}, au_d[3] = {176, 134, 58};
    static const uint8_t lume[3] = {244, 244, 236}, lume_d[3] = {214, 214, 206};
    static const uint8_t shd[3]  = {0, 0, 0};
    hands_init();
    blit_bg(buf, &gmt_bg[0][0], GMT_Y0, GMT_H);
    blit_glyph(buf, gmt_date_px, gmt_date, t->tm_mday - 1, GMT_DATE_X, GMT_DATE_Y, 16, 16, 18);
    struct tm u;
    time_t utc_now = now - cet_offset_sec(t);   // kernel = mistni cas -> UTC
    gmtime_r(&utc_now, &u);
    float sec  = (float)t->tm_sec + g_frac;
    float minf = (float)t->tm_min + sec / 60.0f;
    float hrf  = (float)(t->tm_hour % 12) + minf / 60.0f;
    float utc  = (float)u.tm_hour + minf / 60.0f;
    const int cx = GMT_CLK_X, cy = GMT_CLK_Y;
    int x, y;
    // GMT sipka (nejnize)
    draw_aa_hand(buf, cx + 400, cy + 600, utc * 15.0f, &gp_gmt, shd, shd, 100, 600);
    draw_aa_hand(buf, cx, cy, utc * 15.0f, &gp_gmt, au_l, au_d, 256, 220);
    draw_aa_hand(buf, cx, cy, utc * 15.0f, &gp_gmt_l, lume, lume_d, 256, 220);
    // hodinova: tyc + "Mercedes" kruh s lume
    draw_aa_hand(buf, cx + 450, cy + 700, hrf * 30.0f, &gp_hour, shd, shd, 110, 768);
    draw_aa_hand(buf, cx, cy, hrf * 30.0f, &gp_hour, au_l, au_d, 256, 256);
    draw_aa_hand(buf, cx, cy, hrf * 30.0f, &gp_hour_l, lume, lume_d, 256, 256);
    pt_on(cx, cy, hrf * 30.0f, 20.0f, &x, &y);
    draw_disc(buf, x + 450, y + 700, 1500, shd, 90);
    draw_disc(buf, x, y, 1450, au_d, 256);
    draw_disc(buf, x - 40, y - 40, 1250, au_l, 200);
    draw_disc(buf, x, y, 1050, lume, 256);
    for (int k = 0; k < 3; k++) {          // tri paprsky Mercedes
        int sx, sy;
        pt_on(x, y, hrf * 30.0f + k * 120.0f, 2.2f, &sx, &sy);
        draw_disc(buf, (x + sx) / 2, (y + sy) / 2, 230, au_d, 256);
        draw_disc(buf, sx, sy, 230, au_d, 256);
    }
    // minutova
    draw_aa_hand(buf, cx + 550, cy + 820, minf * 6.0f, &gp_min, shd, shd, 110, 768);
    draw_aa_hand(buf, cx, cy, minf * 6.0f, &gp_min, au_l, au_d, 256, 256);
    draw_aa_hand(buf, cx, cy, minf * 6.0f, &gp_min_l, lume, lume_d, 256, 256);
    draw_disc(buf, cx, cy, 820, au_d, 256);
    // vterinovka: zlata jehla, lume bod se zlatou obrubou, protizavazi
    float as = sec * 6.0f;
    int cwx, cwy;
    pt_on(cx, cy, as + 180.0f, 12.0f, &cwx, &cwy);
    pt_on(cx, cy, as, 45.0f, &x, &y);
    draw_aa_hand(buf, cx + 650, cy + 950, as, &gp_sec, shd, shd, 100, 700);
    draw_disc(buf, x + 650, y + 950, 820, shd, 90);
    draw_aa_hand(buf, cx, cy, as, &gp_sec, au_l, au_d, 256, 200);
    draw_disc(buf, x, y, 800, au_d, 256);
    draw_disc(buf, x, y, 580, lume, 256);
    draw_disc(buf, cwx, cwy, 560, au_d, 256);
    draw_disc(buf, cx, cy, 600, au_l, 256);
    draw_disc(buf, cx, cy, 280, au_d, 256);
}

// nocni hodiny: cerne pozadi, tlumene svetle ruciky, cervena vterinovka
// round = 0 obdelnikovy (dial_night.h), 1 kulaty (dial_nightr.h); geometrie oken je stejna
static void draw_night(color_t *buf,const struct tm *t,const BatteryInfo *bat,int round) {
    static const uint8_t hand[3] = {190, 190, 194};
    static const uint8_t red[3]  = {200,  36,  30};
    hands_init();
    if (round) {
        blit_bg(buf, &nightr_bg[0][0], NIGHTR_Y0, NIGHTR_H);
        blit_glyph(buf, nightr_day_px, nightr_day, t->tm_wday, NIGHT_DAY_X, NIGHT_WIN_Y, 200, 36, 30);
        blit_glyph(buf, nightr_date_px, nightr_date, t->tm_mday - 1, NIGHT_DATE_X, NIGHT_WIN_Y, 200, 36, 30);
    } else {
        blit_bg(buf, &night_bg[0][0], NIGHT_Y0, NIGHT_H);
        blit_glyph(buf, night_day_px, night_day, t->tm_wday, NIGHT_DAY_X, NIGHT_WIN_Y, 200, 36, 30);
        blit_glyph(buf, night_date_px, night_date, t->tm_mday - 1, NIGHT_DATE_X, NIGHT_WIN_Y, 200, 36, 30);
    }
    if (bat && bat->valid_capacity) {
        int pct = bat->capacity_percent;
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        int x0 = NIGHT_BAT_X - 18, y0 = NIGHT_WIN_Y - 3;          // ikonka baterie 11x6
        for (int x = 0; x < 11; x++) { blend_px(buf, x0 + x, y0, 150,150,154, 256); blend_px(buf, x0 + x, y0 + 6, 150,150,154, 256); }
        for (int y = 0; y <= 6; y++) { blend_px(buf, x0, y0 + y, 150,150,154, 256); blend_px(buf, x0 + 10, y0 + y, 150,150,154, 256); }
        blend_px(buf, x0 + 11, y0 + 2, 150,150,154, 256); blend_px(buf, x0 + 11, y0 + 4, 150,150,154, 256);
        blend_px(buf, x0 + 11, y0 + 3, 150,150,154, 256);
        int fill = (pct * 8 + 50) / 100;
        int fr = pct <= 15 ? 200 : 150, fg = pct <= 15 ? 36 : 150, fb = pct <= 15 ? 30 : 154;
        for (int x = 0; x < fill; x++)
            for (int y = 2; y <= 4; y++) blend_px(buf, x0 + 1 + x, y0 + y, fr, fg, fb, 256);
        blit_glyph(buf, night_pct_px, night_pct, pct, NIGHT_BAT_X + 6, NIGHT_WIN_Y, 150, 150, 154);
    }
    float sec  = (float)t->tm_sec + g_frac;
    float minf = (float)t->tm_min + sec / 60.0f;
    float hrf  = (float)(t->tm_hour % 12) + minf / 60.0f;
    const int cx = NIGHT_CLK_X, cy = NIGHT_CLK_Y;
    draw_aa_hand(buf, cx, cy, hrf * 30.0f, &np_hour, hand, hand, 256, 300);
    draw_aa_hand(buf, cx, cy, minf * 6.0f, &np_min, hand, hand, 256, 300);
    draw_disc(buf, cx, cy, 700, hand, 256);
    draw_aa_hand(buf, cx, cy, sec * 6.0f, &np_sec, red, red, 256, 220);
    draw_disc(buf, cx, cy, 420, red, 256);
    draw_disc(buf, cx, cy, 160, (const uint8_t[]){20, 20, 20}, 256);
}

// -----------------------------------------------------------------------------
// Volba ciferniku (swipe na displeji), ulozena v FACE_PATH
// -----------------------------------------------------------------------------
#define FACE_PATH "/data/app/MAINAPP/hodiny.face2"   // novy soubor -> po aktualizaci start na nocnich
#define FACE_COUNT 6      // 0 = Grand Complication, 1 = pilot cerny, 2 = pilot modry, 3 = GMT, 4 = nocni obdelnik, 5 = nocni kulate
#define FACE_NIGHT 4
#define FACE_NIGHT_R 5
#define IS_NIGHT(f) ((f) == FACE_NIGHT || (f) == FACE_NIGHT_R)
static int g_face = FACE_NIGHT;                      // vychozi = nocni hodiny
static void face_load(void) {
    FILE *f = fopen(FACE_PATH, "r");
    if (!f) return;
    char line[16];
    if (fgets(line, sizeof(line), f)) {
        int v = atoi(line);
        if (v >= 0 && v < FACE_COUNT) g_face = v;
    }
    fclose(f);
}
static void face_save(void) {
    FILE *f = fopen(FACE_PATH, "w");
    if (!f) return;
    fprintf(f, "%d\n", g_face);
    fclose(f);
}

// Dotyk /dev/tp: souradnice = framebuffer (overeno ze ZX emulatoru: logicke x = fb_y,
// logicke y = 319 - fb_x). Swipe = posun > 40 px mezi stiskem a pustenim.
// Vraci -1 (swipe vlevo), +1 (vpravo), 0 nic.
static int g_tp_fd = -1;
static int touch_poll(void) {
    static int tx, ty, down, have_start, sx, sy;
    if (g_tp_fd < 0) return 0;
    struct input_event ev[16];
    int n, res = 0;
    while ((n = read(g_tp_fd, ev, sizeof(ev))) >= (int)sizeof(ev[0])) {
        for (int i = 0; i < n / (int)sizeof(ev[0]); i++) {
            if (ev[i].type == EV_ABS) {
                if (ev[i].code == ABS_X || ev[i].code == ABS_MT_POSITION_X) tx = ev[i].value;
                if (ev[i].code == ABS_Y || ev[i].code == ABS_MT_POSITION_Y) ty = ev[i].value;
            } else if (ev[i].type == EV_KEY && ev[i].code == BTN_TOUCH) {
                if (ev[i].value) { down = 1; have_start = 0; }
                else if (down) {
                    down = 0;
                    if (have_start) {
                        int dlx = ty - sy, dly = -(tx - sx);      // posun v logickych souradnicich
                        printf("VHB_TOUCH: %d,%d -> %d,%d (dx %d dy %d)\n", sx, sy, tx, ty, dlx, dly);
                        fflush(stdout);
                        int adx = dlx < 0 ? -dlx : dlx, ady = dly < 0 ? -dly : dly;
                        if (adx > 40 && adx >= ady) res = dlx < 0 ? -1 : 1;
                        else if (ady > 40) res = dly < 0 ? -1 : 1;    // osy jinak, aspon prepnout
                    }
                }
            } else if (ev[i].type == EV_SYN && down && !have_start) {
                sx = tx; sy = ty; have_start = 1;
            }
        }
    }
    return res;
}

// -----------------------------------------------------------------------------
// Menu – 3 stránky
// -----------------------------------------------------------------------------
void draw_menu_screen(color_t *buffer,color_t text_color,int page) {
    char title[64];
    snprintf(title,sizeof(title),"Hacked PAX S920  menu(%d)",page);
    draw_text(buffer,10,100,title,red);
 
     if (page == 1) {
        draw_text(buffer,10,120," (2) PacMan",          text_color);
        draw_text(buffer,10,130," (3) ZX Spectrum",     text_color);
        draw_text(buffer,10,140," (4) CS retro 8bit",   text_color);
        draw_text(buffer,10,150," (5) GBC Tetris",      text_color);
        draw_text(buffer,10,160," (6) emulator PMI-80", text_color);
        draw_text(buffer,10,170," (7) some Pictures",   text_color);
        draw_text(buffer,10,180," (8) classic DOOM",    text_color);
        draw_text(buffer,10,190," (9) TELNET server",   text_color);
        draw_text(buffer,10,200," (0) The End", text_color);
        draw_text(buffer,10,220," (F) next menu page ...", blue);
                
    } else if (page == 2) {
  
        draw_text(buffer,10,120," (2) Zajac",           text_color);
        draw_text(buffer,10,130," (3) RockBox",         text_color);
        draw_text(buffer,10,140," (4) local terminal",  text_color);
        draw_text(buffer,10,150," (5) Nu Pogodi ",      text_color);
        draw_text(buffer,10,160," (6) Apple Emulator ", text_color);
        draw_text(buffer,10,170," (7) 8086 emulator",   text_color);
        draw_text(buffer,10,180," (8) TI-59 kalkulacka",text_color);
        draw_text(buffer,10,190," (9) OLD gameboy",   text_color);
        draw_text(buffer,10,200," (0) End of game",  text_color);
        draw_text(buffer,10,220," (F) next menu page ...", blue);
    } else if (page == 3) {
  
        draw_text(buffer,10,120," (2) WINAMP + radio",   text_color);
        draw_text(buffer,10,130," (3) TELETEXT",   text_color);
        draw_text(buffer,10,140," (4) RSS ctecka",   text_color);
        draw_text(buffer,10,150," (5) ATM print",   text_color);
        draw_text(buffer,10,160," (6) PlayWav", text_color);
        draw_text(buffer,10,170," (7) WIFIprinter",   text_color);
        draw_text(buffer,10,180," (8) SEGA Genesis", text_color);
        draw_text(buffer,10,190," (9) WIFIupdate",   yellow);
        draw_text(buffer,10,200," (0) Escape from future",  text_color);
        draw_text(buffer,10,220," (F) next menu page ...", blue);
    } else if (page == 4) {

        draw_text(buffer,10,120," (2) 386 WIN 3.1",  text_color);
        draw_text(buffer,10,130," (3) ROOT patch/status", red);
        draw_text(buffer,10,140," (4) SSH server",    red);
        draw_text(buffer,10,150," (5) telnet ROOT",  red);
        draw_text(buffer,10,160," (6) C64 emulator",  text_color);
        draw_text(buffer,10,170," (7) RADAR plane/meteo", text_color);
        draw_text(buffer,10,180," (8) VideoTEST",    text_color);
        draw_text(buffer,10,190," (9) SORD M5",      text_color);
        draw_text(buffer,10,200," (0) The End",      text_color);
        draw_text(buffer,10,220," (F) next menu page ...", blue);
    }
}

// -----------------------------------------------------------------------------
// Jeden snimek: page 0 = rucickove hodiny na bilem, 1..4 = menu na cernem
// -----------------------------------------------------------------------------
void render_frame(color_t *buffer,int menu_page,time_t now) {
    struct tm *t = localtime(&now);
    if (!t) {
        static struct tm dummy;
        memset(&dummy,0,sizeof(dummy));
        t = &dummy;
    }

    // baterii cteme jen 1x za sekundu (snimky jdou 8x za sekundu)
    static BatteryInfo bat;
    static int bat_ok = 0;
    static time_t bat_t = 0;
    if (now != bat_t) { bat_t = now; bat_ok = (read_battery_info(&bat) == 0); }
    color_t fg = (menu_page == 0) ? black : white;
    if (menu_page == 0 && IS_NIGHT(g_face)) fg = 0x4208;   // tlumena seda na cernem

    if (menu_page == 0) {
        clear_buffer(buffer,IS_NIGHT(g_face) ? black : white);
        if (IS_NIGHT(g_face)) draw_night(buffer,t,bat_ok ? &bat : NULL,g_face == FACE_NIGHT_R);
        else if (g_face == 1 || g_face == 2) draw_pilot(buffer,t,bat_ok ? &bat : NULL,g_face == 2);
        else if (g_face == 3) draw_gmt(buffer,t,now);
        else draw_home_screen(buffer,t,now,bat_ok ? &bat : NULL);
    } else {
        clear_buffer(buffer,black);
    }

    // datum a digitální čas kreslíme vždy stejně jako dřív
    draw_date_line(buffer,10,280,t,fg);
    displayTime(buffer,t->tm_hour,t->tm_min,t->tm_sec,fg);

    if (bat_ok) {
        draw_battery_info(buffer,10,290,fg,&bat);
    }

    if (menu_page >= 1) {
        draw_menu_screen(buffer,white,menu_page);

        double free_data = get_available_space_mb("/data");
        double free_tmp  = get_available_space_mb("/tmp");
        char line[64];

        draw_text(buffer,10,240,"Free space ...",white);
        snprintf(line,sizeof(line),"/data: %.2f MB",free_data);
        draw_text(buffer,10,250,line,white);
        snprintf(line,sizeof(line),"/tmp:  %.2f MB",free_tmp);
        draw_text(buffer,10,260,line,white);
    }
}

// -----------------------------------------------------------------------------
// _init
// -----------------------------------------------------------------------------
int _init(void) {
    printf("Start... Loader\n");
    fflush(stdout);

    // Kernel drzi MISTNI cas (SEC/SELC) - stejne jako firmware PAX a jeho
    // konfigurace casu; timesync.sh zapisuje take mistni cas. Zobrazujeme ho
    // tedy bez prepoctu (UTC0). Spoustene aplikace TZ zdedi.
    setenv("TZ", "UTC0", 1);
    tzset();

    // Jednou za boot: synchronizace casu z internetu jako root (jen kdyz
    // je zarizeni zapatchovane). Neblokuje - odpojeny potomek.
    if (access("/data/app/MAINAPP/su/loader", X_OK) == 0 &&
        access("/tmp/.tsynced", F_OK) != 0) {
        int tf = open("/tmp/.tsynced", O_WRONLY | O_CREAT, 0644);
        if (tf >= 0) close(tf);
        pid_t cp = fork();
        if (cp == 0) {
            setsid();
            setenv("ROOTSHELL", "/data/app/MAINAPP/timesync.sh", 1);
            chdir("/data/app/MAINAPP/su");
            execl("/data/app/MAINAPP/su/loader", "loader", (char *)0);
            _exit(127);
        }
    }

    // Automaticky test (bez obsluhy): kdyz existuje /data/app/MAINAPP/autobt.flag,
    // spusti JEDNOU za boot patch.so v rezimu bez obrazovky (BT test). Pojistky
    // proti smycce: flag se smaze a /tmp/.autobt_done zajisti max. 1 beh na boot.
    if (access("/data/app/MAINAPP/autobt.flag", F_OK) == 0 &&
        access("/tmp/.autobt_done", F_OK) != 0) {
        int t1 = open("/tmp/.autobt_done", O_WRONLY | O_CREAT, 0644); if (t1 >= 0) close(t1);
        unlink("/data/app/MAINAPP/autobt.flag");
        int t2 = open("/tmp/.autobt_run", O_WRONLY | O_CREAT, 0666); if (t2 >= 0) close(t2);
        launch_single_module("patch.so");   // po skonceni Loader znovu spusti hodiny
    }

    // Obecny automaticky test: autorun.flag obsahuje jmeno modulu (napr. "so/rss.so"),
    // spusti se JEDNOU za boot (flag se smaze), modul si pozna svuj testovaci rezim sam.
    if (access("/data/app/MAINAPP/autorun.flag", F_OK) == 0 &&
        access("/tmp/.autorun_done", F_OK) != 0) {
        char mod[64] = "";
        FILE *af = fopen("/data/app/MAINAPP/autorun.flag", "r");
        if (af) { if (fgets(mod, sizeof(mod), af)) { char *e = strpbrk(mod, "\r\n "); if (e) *e = 0; } fclose(af); }
        int t1 = open("/tmp/.autorun_done", O_WRONLY | O_CREAT, 0644); if (t1 >= 0) close(t1);
        unlink("/data/app/MAINAPP/autorun.flag");
        if (mod[0] && !strstr(mod, "..")) launch_single_module(mod);
    }

    // Bluetooth autostart (patch.so menu 6 -> 9): kdyz existuje btauto.flag,
    // spusti JEDNOU za boot patch.so, ten bez obrazovky nastartuje BTstack
    // (sparovana klavesnice/mys/joystick) a vrati se zpet do hodin.
    if (access("/data/app/MAINAPP/btauto.flag", F_OK) == 0 &&
        access("/tmp/.btauto_done", F_OK) != 0) {
        int t1 = open("/tmp/.btauto_done", O_WRONLY | O_CREAT, 0644); if (t1 >= 0) close(t1);
        int t2 = open("/tmp/.btauto_run", O_WRONLY | O_CREAT, 0666); if (t2 >= 0) close(t2);
        launch_single_module("patch.so");   // po skonceni Loader znovu spusti hodiny
    }

    int fb_fd = -1;
    color_t *fbp = fb_init(&fb_fd);
    if (!fbp) return EXIT_FAILURE;

    color_t *buffer = (color_t *)malloc(SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
    if (!buffer) {
        perror("Error allocating memory for buffer");
        fflush(stderr);
        fb_close(fbp,fb_fd);
        return EXIT_FAILURE;
    }

    face_load();
    g_tp_fd = open("/dev/tp", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (g_tp_fd < 0) perror("open /dev/tp");

    int tty_fd = kbd_init();
    if (tty_fd < 0) {
        free(buffer);
        fb_close(fbp,fb_fd);
        return EXIT_FAILURE;
    }

    // Vyckaci "settle" faze: po navratu z aplikace jeste ~300 ms dojizdeji
    // klavesy (uvolneni ukoncovaci klavesy atd.) – zahazuj je, nez spustime menu.
    for (int i = 0; i < 15; i++) {
        kbd_flush();
        usleep(20000); // 15 * 20ms = 300ms
    }
    kbd_flush();

    int xc = SCREEN_HEIGHT / 2;
    int yc = SCREEN_WIDTH  / 2;
    int r  = SCREEN_HEIGHT / 2 - 10;


    int menu_page = 0; // 0 = jen hodiny, 1..4 = menu stránky
    time_t last_drawn = 0;
    int last_page = -1;

    (void)xc; (void)yc; (void)r;   // puvodni rucickove hodiny (draw_clock_face) uz se nepouzivaji

    int last_tick = -1;
    while (1) {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        time_t now = tv.tv_sec;
        int tick = (int)(tv.tv_usec / 125000);          // 8 kroku za sekundu (jako 28800 A/h)

        int sw = touch_poll();
        if (sw) {
            g_face = (g_face + (sw < 0 ? 1 : FACE_COUNT - 1)) % FACE_COUNT;   // vlevo = dalsi
            face_save();
            menu_page = 0;
            last_page = -1;
            printf("VHB_FACE: %d\n", g_face);
            fflush(stdout);
        }

        // prekreslujeme pri zmene sekundy / stranky, na hodinach i pri kazde 1/8 s
        if (now != last_drawn || menu_page != last_page || (menu_page == 0 && tick != last_tick)) {
            last_drawn = now;
            last_page  = menu_page;
            last_tick  = tick;
            g_frac = tick / 8.0f;
            render_frame(buffer,menu_page,now);
            memcpy(fbp, buffer, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
        }

        char key;
        int k = kbd_read_char(tty_fd,&key);
        if (k == -1) {
            break;
        } else if (k == 1) {
            last_page = -1;   // po klavese vzdy prekreslit
            printf("VHB_KEY: %c\n", key);
            printf("VHB_ASC: %d\n", (unsigned char)key);
            fflush(stdout);

            if (key == '0') {   // jednicka se neda pouzit protoze 1 vraci i klavesa func
                break;
                
            } else if (key == '9') {
                 if (menu_page <= 1) {
                    launch_single_module("telnet.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("PAXGBCold.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("so/WIFIupdate.so");
                }
                        if (menu_page == 4) {
                    launch_single_module("so/sordm5.so");   // SORD M5 (AI/sordm5)
                }
            }
       
             else if (key == '8') {
                 if (menu_page <= 1) {
                    launch_L_module("microsfot.so"); // nevracet se z toho do hodin
                   // usleep(500000); 
                    launch_single_module("DOOM.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("so/ti59.so");   // TI-59 / TI-58C (AI/ti59, jadro Calc-U-59); radio je ve Winampu (3. strana, 2)
                }
                        if (menu_page == 3) {
                    launch_single_module("genesis.so");
                }
                        if (menu_page == 4) {
                    launch_single_module("so/videotest.so");  // VideoTEST - hriste na video (AI/videotest)
                }
            }
      
      else if (key == '7') {
                 if (menu_page <= 1) {
                    launch_single_module("BMPview.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("pcxtemulator.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("so/wifiprinter.so");
                }
                        if (menu_page == 4) {
                    launch_single_module("so/radar.so");     // radar letadel + meteo CHMU (AI/radar)
                }
            }
      
      else if (key == '6') {
                 if (menu_page <= 1) {
                    launch_single_module("PMI80.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("AppleEmulator.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("so/playwav.so");
                }
                        if (menu_page == 4) {
                    launch_single_module("emulC64.so");
                }
            }
      
      else if (key == '5') {
                 if (menu_page <= 1) {
                    launch_single_module("PAXGBC.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("nupagadi.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("so/ATM.so");
                }
                        if (menu_page == 4) {
                    launch_single_module("telnetroot.so");   // telnet root shell (port 2323)
                }
            }
      
      else if (key == '4') {
                 if (menu_page <= 1) {
                    launch_single_module("so/csretro.so");   // CS retro 8bit: Ondra, PMD 85 (AI/csretro)
                }
                   if (menu_page == 2) {
                    launch_single_module("tinyterm.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("so/rss.so");
                }
                        if (menu_page == 4) {
                    launch_single_module("sshserver.so");   // SSH server (dropbear jako root)
                }
            }
      
      else if (key == '3') {
                 if (menu_page <= 1) {
                    launch_single_module("zxemu.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("rockbox.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("so/teletext.so");
                }
                        if (menu_page == 4) {
                    launch_single_module("patch.so");   // ROOT patch / status
                }
            }
      
      else if (key == '2') {
                 if (menu_page <= 1) {
                    launch_single_module("paxman.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("rustload.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("so/winamp.so");
                }
                        if (menu_page == 4) {
                    launch_single_module("pc386.so");   // tiny386 + Windows 3.1 (AI/pc386)
                }
            }
      
             else if (key == '[') { // key F
                // cyklování menu 1-2-3-4
                      menu_page++ ;
                      printf("VHB_menuPAGE: %d\n",menu_page);
                      fflush(stdout);
                    if (menu_page > 4) menu_page = 1;
                
		}
		   else if (key == 10 || key == 13) { // green key
                // cyklování menu clock
                    menu_page = (menu_page == 0) ? 1 : 0;
            }
        }

        // Mírná pauza po vykreslení, aby se snížila spotřeba CPU; na hodinach
        // dospat presne do dalsiho 1/8 s kroku, at vterinovka jde rovnomerne
        if (menu_page == 0) {
            gettimeofday(&tv, NULL);
            int rest = 125000 - (int)(tv.tv_usec % 125000);
            usleep(rest < 25000 ? rest : 5000);
        } else {
            usleep(20000); // 20ms
        }

    }

    free(buffer);
    fb_close(fbp,fb_fd);
    kbd_close(tty_fd);
    printf("Konec... Loader\n");
    fflush(stdout);
    return EXIT_SUCCESS;
}

