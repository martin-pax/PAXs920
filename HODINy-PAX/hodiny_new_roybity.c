// -----------------------------------------------------------------------------
// PAX S920 – Hodiny + launcher + 3stránkové menu
// Vstup:   /dev/tty0 (neblokující)
// Výstup:  /dev/fb   (320x240 RGB565, displej "nastojato")
// Entry:   _init() (místo main())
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

// Fix pro usleep warning
#define _POSIX_C_SOURCE 199309L 

#define FB_PATH      "/dev/fb"
#define TTY_PATH     "/dev/tty0"

#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#define BPP           2      // bytes per pixel (RGB565)

#define CP_PATH       "/data/app/MAINAPP/bin/cp"
#define LIB_DIR       "/data/app/MAINAPP/lib"
#define LIB_OSAL_PATH "/data/app/MAINAPP/lib/libosal.so"
#define LOADER_PATH   "/data/app/MAINAPP/Loader"
#define L_PATH        "/data/app/MAINAPP/L"

typedef unsigned short color_t;

    color_t black = 0x0000;
    color_t white = 0xFFFF;
    color_t blue = 0x001F;  // Modrá pro sekundovou ručičku
    color_t red = 0xF800;   // Červená pro minutovou ručičku
    color_t yellow = 0xFFE0; // Žlutá pro hodinovou ručičku

// -----------------------------------------------------------------------------
// SEGMENTOVE KONSTANTY PRO 7-SEGMENTOVE ZOBRAZENI
// -----------------------------------------------------------------------------
#define SEG_W_THICK 14  // tloušťka vertikálního segmentu
#define SEG_H_CORE  50  // délka jádra vert. segmentu (menší než dříve, pro kompaktnost)
#define SEG_L_CORE  30  // délka jádra horizontálního segmentu
#define SEG_T_THICK 14  // tloušťka horizontálního segmentu
#define DIAG_RADIUS 7   // Poloměr zaoblení/zkosení
#define GAP         2   // Mezera mezi segmenty (v pixelech)

// Segment masky (A..G, 0x3F = ABCDEF, 0x7F = ABCDEFG)
uint8_t segmask[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66,
    0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

// -----------------------------------------------------------------------------
// ZBYTEK PŮVODNÍCH DAT (font, segments, days_of_week, BatteryInfo)
// -----------------------------------------------------------------------------

// 8x8 font – původní tabulka
// ... (PONECHÁNO BEZE ZMĚNY) ...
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



const char *days_of_week[] = {
    "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"
};

typedef struct {
    int  capacity_percent;
    int  voltage_raw;
    char status[128];
    int  valid_capacity;
    int  valid_voltage;
    int  valid_status;
} BatteryInfo;


// -----------------------------------------------------------------------------
// Grafika – funkce draw_pixel, draw_line, draw_circle, draw_hand, clear_buffer
// PONECHÁNO BEZE ZMĚNY
// -----------------------------------------------------------------------------
void draw_pixel(color_t *buffer, int x, int y, color_t color) {
    if (y >= 0 && y < SCREEN_WIDTH && x >= 0 && x < SCREEN_HEIGHT) {
        buffer[(SCREEN_WIDTH * SCREEN_HEIGHT) -
               ((SCREEN_HEIGHT - x) * SCREEN_WIDTH + y)] = color;
    }
}
void draw_line(color_t *buffer,int x0,int y0,int x1,int y1,color_t color) {
    // ... (původní implementace) ...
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
    // ... (původní implementace) ...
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
// PONECHÁNO BEZE ZMĚNY
// -----------------------------------------------------------------------------
void draw_char(color_t *buffer,int x,int y,char c,color_t color) {
// ... (původní implementace) ...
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
// ... (původní implementace) ...
    while (*text) {
        draw_char(buffer,x,y,*text,color);
        x += 8;
        text++;
    }
}

// -----------------------------------------------------------------------------
// NOVÉ 7-SEGMENTOVÉ HODINY (s mezerami a zaoblenými rohy)
// -----------------------------------------------------------------------------

// Pomocná funkce pro vyplnění obdélníku/čtverce (jádra segmentu)
void draw_rect_solid(color_t *buffer, int x, int y, int w, int h, color_t col)
{
    for (int yy = 0; yy < h; yy++)
        for (int xx = 0; xx < w; xx++)
            draw_pixel(buffer, x + xx, y + yy, col);
}

// Kreslí jeden zaoblený/zkosený segment (nahrazuje draw_tapered_segment)
void draw_segment_final(color_t *buffer, int x, int y, int length, int thickness, int horiz, color_t col)
{
    int DIAG = DIAG_RADIUS;
    
    if (!horiz) { // Vertikální segmenty (dole/nahoře zkosené)
        
        // 1. Zkosení/zaoblení nahoře (zúžuje se DOVNITŘ)
        for (int i = 0; i < DIAG; i++) {
            int w = thickness - 2 * (DIAG - i); // Zužování
            if (w < 1) w = 1;
            draw_rect_solid(buffer, x + (thickness - w) / 2, y + i, w, 1, col);
        }

        // 2. Jádro (obdélník uprostřed)
        draw_rect_solid(buffer, x, y + DIAG, thickness, length, col);

        // 3. Zkosení/zaoblení dole (zúžuje se DOVNITŘ - orientace opravena)
        for (int i = 0; i < DIAG; i++) {
            int w = thickness - 2 * i; // Zužování
            if (w < 1) w = 1;
            draw_rect_solid(buffer, x + (thickness - w) / 2, y + DIAG + length + i, w, 1, col);
        }
    }
    else { // Horizontální segmenty (vlevo/vpravo zkosené)

        // 1. Zkosení/zaoblení vlevo
        for (int i = 0; i < DIAG; i++) {
            int h = thickness - 2 * (DIAG - i); // Zužování
            if (h < 1) h = 1;
            draw_rect_solid(buffer, x + i, y + (thickness - h) / 2, 1, h, col);
        }

        // 2. Jádro (obdélník uprostřed)
        draw_rect_solid(buffer, x + DIAG, y, length, thickness, col);

        // 3. Zkosení/zaoblení vpravo
        for (int i = 0; i < DIAG; i++) {
            int h = thickness - 2 * i; // Zužování
            if (h < 1) h = 1;
            draw_rect_solid(buffer, x + DIAG + length + i, y + (thickness - h) / 2, 1, h, col);
        }
    }
}

// horizontální segment
void segH(color_t *buffer, int x, int y, color_t col)
{
    // Segment je zkrácen o GAP na obou stranách
    draw_segment_final(buffer, x + GAP, y, SEG_L_CORE - 2 * GAP, SEG_T_THICK, 1, col); 
}

// vertikální segment
void segV(color_t *buffer, int x, int y, color_t col)
{
    // Segment je zkrácen o GAP na obou stranách
    draw_segment_final(buffer, x, y + GAP, SEG_H_CORE - 2 * GAP, SEG_W_THICK, 0, col); 
}

// vykreslení jedné číslice
void draw_digit(color_t *buffer, int d, int x, int y, color_t c)
{
    if (d < 0 || d > 9) return;
    uint8_t m = segmask[d];

    // X posuny: Zohledňují zkosení
    int X_H_START = x + SEG_W_THICK;
    int X_V_RIGHT = x + SEG_W_THICK + SEG_L_CORE;

    // Y posuny: Zohledňují tloušťku/zkosení a délku jádra
    int Y_TOP_H = y;                                  // Segment a
    int Y_TOP_V = y + SEG_T_THICK;                    // Segmenty f, b
    int Y_MID_H = Y_TOP_V + SEG_H_CORE;               // Segment g
    int Y_BOT_V = Y_MID_H + SEG_T_THICK;              // Segmenty e, c
    int Y_BOT_H = Y_BOT_V + SEG_H_CORE;               // Segment d

    // Segmenty jsou umístěny tak, aby se zkosení překrývalo s tloušťkou sousedního segmentu.

    // a (top)
    if (m & 1) segH(buffer, X_H_START - DIAG_RADIUS, Y_TOP_H, c);

    // b (top-right)
    if (m & 2) segV(buffer, X_V_RIGHT, Y_TOP_V - DIAG_RADIUS, c);

    // c (bottom-right)
    if (m & 4) segV(buffer, X_V_RIGHT, Y_BOT_V - DIAG_RADIUS, c);

    // d (bottom)
    if (m & 8) segH(buffer, X_H_START - DIAG_RADIUS, Y_BOT_H, c);

    // e (bottom-left)
    if (m & 16) segV(buffer, x, Y_BOT_V - DIAG_RADIUS, c);

    // f (top-left)
    if (m & 32) segV(buffer, x, Y_TOP_V - DIAG_RADIUS, c);

    // g (middle)
    if (m & 64) segH(buffer, X_H_START - DIAG_RADIUS, Y_MID_H, c);
}

// Původní funkce drawDigit, která se už NEPOUŽIJE
/*
void drawDigit(color_t *buffer,int x,int y,int digit) {
    // ... původní kód ...
}
*/

// Nová funkce pro zobrazení času, která používá draw_digit
void displayTime(color_t *buffer,int hour,int minute) {
    // Definujeme pozice v pixelech pro nové segmenty
    // Jedna číslice je přibližně: SEG_W_THICK + SEG_L_CORE + SEG_W_THICK = 14+30+14 = 58
    // + 2*DIAG + 2*GAP na okrajích
    
    // Šířka jedné číslice (box pro draw_digit)
    int DIGIT_W = SEG_W_THICK * 2 + SEG_L_CORE + 2 * DIAG_RADIUS;
    
    // Celková šířka 4 číslice + 1 dvojtečka: 4*DIGIT_W + 20 (dvojtečka)
    int TOTAL_W = 4 * DIGIT_W + 20;
    
    // CENTROVÁNÍ ČASU
    // Pozice X: Zobrazení je orientováno nastojato (x=výška, y=šířka)
    int X_START = 20; // Pevná pozice pro výšku
    int Y_START = (SCREEN_WIDTH - TOTAL_W) / 2;
    
    int CURRENT_Y = Y_START;
    
    color_t TIME_COLOR = white; // nebo red, blue, jak chcete

    // HODINY (Hh/10)
    draw_digit(buffer, hour / 10, X_START, CURRENT_Y, TIME_COLOR);
    CURRENT_Y += DIGIT_W;
    
    // HODINY (Hh%10)
    draw_digit(buffer, hour % 10, X_START, CURRENT_Y, TIME_COLOR);
    CURRENT_Y += DIGIT_W;

    // Dvojtečka
    int COLON_THICK = 10;
    int COLON_H_SEP = (SEG_H_CORE + SEG_T_THICK) / 2; // Střed mezery mezi G a A segmenty
    
    // Horní tečka
    draw_rect_solid(buffer, X_START + COLON_H_SEP - COLON_THICK/2, CURRENT_Y + COLON_THICK/2, COLON_THICK, COLON_THICK, TIME_COLOR);
    // Spodní tečka
    draw_rect_solid(buffer, X_START + COLON_H_SEP + SEG_T_THICK + SEG_H_CORE - COLON_THICK/2, CURRENT_Y + COLON_THICK/2, COLON_THICK, COLON_THICK, TIME_COLOR);
    CURRENT_Y += 20; // Mezera pro dvojtečku

    // MINUTY (Mm/10)
    draw_digit(buffer, minute / 10, X_START, CURRENT_Y, TIME_COLOR);
    CURRENT_Y += DIGIT_W;
    
    // MINUTY (Mm%10)
    draw_digit(buffer, minute % 10, X_START, CURRENT_Y, TIME_COLOR);
    // Sekundy se v tomto kompaktním zobrazení obvykle vynechávají.
}


// -----------------------------------------------------------------------------
// Baterka + FS
// PONECHÁNO BEZE ZMĚNY
// -----------------------------------------------------------------------------
static int read_line_from_file(const char *path,char *buf,size_t bufsize) {
// ... (původní implementace) ...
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
// ... (původní implementace) ...
    struct statvfs stat;
    if (statvfs(path,&stat) != 0) {
        perror("Chyba při volání statvfs");
        fflush(stderr);
        return -1.0;
    }
    return (double)stat.f_bsize * stat.f_bavail / (1024.0 * 1024.0);
}

int read_battery_info(BatteryInfo *info) {
// ... (původní implementace) ...
    if (!info) return -1;
    memset(info,0,sizeof(*info));
    char buf[256];

    if (read_line_from_file("/sys/class/power_supply/battery/capacity",buf,sizeof(buf)) == 0) {
        info->capacity_percent = atoi(buf);
        info->valid_capacity   = 1;
    }
    if (read_line_from_file("/sys/class/power_supply/battery/voltage_now",buf,sizeof(buf)) == 0) {
        info->voltage_raw   = atoi(buf);
        info->valid_voltage = 1;
    }
    if (read_line_from_file("/sys/class/power_supply/battery/status",buf,sizeof(buf)) == 0) {
        strncpy(info->status,buf,sizeof(info->status)-1);
        info->status[sizeof(info->status)-1] = '\0';
        info->valid_status = 1;
    }
    return (info->valid_capacity || info->valid_voltage || info->valid_status) ? 0 : -1;
}

void draw_battery_info(color_t *buffer,int x,int base_y,color_t color,const BatteryInfo *bat) {
// ... (původní implementace) ...
    char line[128];
    if (bat->valid_capacity) {
        snprintf(line,sizeof(line),"Accu capacity: %02d %%",bat->capacity_percent);
        draw_text(buffer,x,base_y,line,color);
    }
    if (bat->valid_voltage) {
        int mv = bat->voltage_raw / 1000;
        snprintf(line,sizeof(line),"Battery voltage %02d mV",mv);
        draw_text(buffer,x,base_y+10,line,color);
    }
    if (bat->valid_status) {
        snprintf(line,sizeof(line),"Status: %s",bat->status);
        draw_text(buffer,x,base_y+20,line,color);
    }
}


// -----------------------------------------------------------------------------
// Framebuffer + klávesnice
// PONECHÁNO BEZE ZMĚNY
// -----------------------------------------------------------------------------
color_t *fb_init(int *out_fd) {
// ... (původní implementace) ...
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
// ... (původní implementace) ...
    if (fbp) munmap(fbp,SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
    if (fb_fd >= 0) close(fb_fd);
}

int kbd_init(void) {
// ... (původní implementace) ...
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
    return tty_fd;
}

void kbd_close(int tty_fd) {
// ... (původní implementace) ...
    if (tty_fd >= 0) close(tty_fd);
}

int kbd_read_char(int tty_fd,char *out_char) {
// ... (původní implementace) ...
    if (tty_fd < 0 || !out_char) return -1;
    fd_set set;
    struct timeval timeout;

    FD_ZERO(&set);
    FD_SET(tty_fd,&set);
    timeout.tv_sec  = 0;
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
// PONECHÁNO BEZE ZMĚNY
// -----------------------------------------------------------------------------
static int copy_module_to_libosal(const char *module_name) {
// ... (původní implementace) ...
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
    printf("launch_single_module(%s) – chyba, Loader se nespustil.\n",module_name);
    fflush(stdout);
}


// -----------------------------------------------------------------------------
// Hodiny + datum
// PONECHÁNO BEZE ZMĚNY
// -----------------------------------------------------------------------------
void draw_clock_face(color_t *buffer,int xc,int yc,int r,color_t color) {
// ... (původní implementace) ...
    int radius = SCREEN_WIDTH / 3;
    draw_circle(buffer,xc,yc,r,color);
    draw_circle(buffer,xc,yc,r-4,color);

    for (int i = 1; i <= 12; i++) {
        double angle = (i - 3) * (M_PI / 6.0);
        int x1 = xc + (int)((radius - 10) * cos(angle));
        int y1 = yc + (int)((radius - 10) * sin(angle));
        int x2 = xc + (int)((radius - 5)  * cos(angle));
        int y2 = yc + (int)((radius - 5)  * sin(angle));
        draw_line(buffer,x1,y1,x2,y2,color);
    }

    // Původní drawDigit nahrazeno prázdným místem, aby nedošlo ke konfliktu s novým kódem.
    // drawDigit(buffer,30,28,1);
    // drawDigit(buffer,30,38,2);
    // drawDigit(buffer,82,36,6);
    // drawDigit(buffer,56,58,3);
    // drawDigit(buffer,56,13,9);
}

void draw_clock_hands(color_t *buffer,int xc,int yc,int r,const struct tm *t) {
// ... (původní implementace) ...
    float sec_angle  = (float)t->tm_sec * 6.0f * (float)M_PI / 180.0f;
    float min_angle  = (float)t->tm_min * 6.0f * (float)M_PI / 180.0f
                     + (float)t->tm_sec * 0.1f * (float)M_PI / 180.0f;
    float hour_angle = (float)t->tm_hour * 30.0f * (float)M_PI / 180.0f
                     + (float)t->tm_min  * 0.5f * (float)M_PI / 180.0f;

    draw_hand(buffer,xc,yc,sec_angle  - (float)M_PI/2.0f,r-10,blue);
    draw_hand(buffer,xc,yc,min_angle  - (float)M_PI/2.0f,r-20,red);
    draw_hand(buffer,xc,yc,hour_angle - (float)M_PI/2.0f,r-40,yellow);
}

void draw_date_line(color_t *buffer,int x,int y,const struct tm *t,color_t color) {
// ... (původní implementace) ...
    char date_str[64];
    const char *dow = days_of_week[t->tm_wday];
    snprintf(date_str,sizeof(date_str),"%02d. %02d. %04d - %s",
             t->tm_mday,t->tm_mon+1,t->tm_year+1900,dow);
    draw_text(buffer,x,y,date_str,color);
}


// -----------------------------------------------------------------------------
// Menu – 3 stránky
// PONECHÁNO BEZE ZMĚNY
// -----------------------------------------------------------------------------
void draw_menu_screen(color_t *buffer,color_t text_color,int page) {
// ... (původní implementace) ...
    char title[64];
    snprintf(title,sizeof(title),"Hacked PAX S920  menu(%d)",page);
    draw_text(buffer,10,100,title,red);

    if (page == 1) {

        draw_text(buffer,10,120," (2) PacMan",          text_color);
        draw_text(buffer,10,130," (3) ZX Spectrum",     text_color);
        draw_text(buffer,10,140," (4) BadApple video",  text_color);
        draw_text(buffer,10,150," (5) GBC Tetris",      text_color);
        draw_text(buffer,10,160," (6) emulator PMI-80", text_color);
        draw_text(buffer,10,170," (7) some Pictures",   text_color);
        draw_text(buffer,10,180," (8) classic DOOM",    text_color);
        draw_text(buffer,10,190," (9) TELNET server",   text_color);
        draw_text(buffer,10,200," (0) The End", text_color);
        draw_text(buffer,10,220," (F) next menu page ...", blue);
                
    } else if (page == 2) {
  
        draw_text(buffer,10,120," (2) Zajac",           text_color);
        draw_text(buffer,10,130," (3) RockBox",         text_color);
        draw_text(buffer,10,140," (4) local terminal",  text_color);
        draw_text(buffer,10,150," (5) Nu Pogodi ",      text_color);
        draw_text(buffer,10,160," (6) Apple Emulator ", text_color);
        draw_text(buffer,10,170," (7) 8086 emulator",   text_color);
        draw_text(buffer,10,180," (8) MP3 online radio",text_color);
        draw_text(buffer,10,190," (9) OLD gameboy",   text_color);
        draw_text(buffer,10,200," (0) End of game",  text_color);
        draw_text(buffer,10,220," (F) next menu page ...", blue);
    } else if (page == 3) {
  
        draw_text(buffer,10,120," (2) free slot",   text_color);
        draw_text(buffer,10,130," (3) free slot",   red);
        draw_text(buffer,10,140," (4) free slot",   blue);
        draw_text(buffer,10,150," (5) free slot",   yellow);
        draw_text(buffer,10,160," (6) free slot", text_color);
        draw_text(buffer,10,170," (7) free slot",   text_color);
        draw_text(buffer,10,180," (8) free slot",    text_color);
        draw_text(buffer,10,190," (9) free slot",   text_color);
        draw_text(buffer,10,200," (0) Escape from future",  text_color);
        draw_text(buffer,10,220," (F) next menu page ...", blue);
    }
}


// -----------------------------------------------------------------------------
// _init
// -----------------------------------------------------------------------------
int _init(void) {
    printf("Start... Loader\n");
    fflush(stdout);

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

    int tty_fd = kbd_init();
    if (tty_fd < 0) {
        free(buffer);
        fb_close(fbp,fb_fd);
        return EXIT_FAILURE;
    }

    int xc = SCREEN_HEIGHT / 2;
    int yc = SCREEN_WIDTH  / 2;
    int r  = SCREEN_HEIGHT / 2 - 10;




    int menu_page = 0; // 0 = jen hodiny, 1..3 = menu stránky

    while (1) {
        time_t now = time(NULL);
        struct tm *t = localtime(&now);
        if (!t) {
            static struct tm dummy;
            memset(&dummy,0,sizeof(dummy));
            t = &dummy;
        }

        clear_buffer(buffer,black);

        if (menu_page == 0) {
            // jen hodiny
            draw_clock_face(buffer,xc,yc,r,white);
            draw_clock_hands(buffer,xc,yc,r,t);
        }

        // datum a digitální čas
        draw_date_line(buffer,10,280,t,white);
        
        // VYUŽITÍ NOVÉ displayTime
        displayTime(buffer,t->tm_hour,t->tm_min);
        // Ponecháváme původní sekundové odpočítávání dole (i když v tomto případě se segmenty
        // nepřekrývají s analogem, ale to je věc designu)
        char sec_str[32];
        snprintf(sec_str, sizeof(sec_str), "Sec: %02d", t->tm_sec);
        draw_text(buffer, 10, 5, sec_str, white);


        BatteryInfo bat;
        if (read_battery_info(&bat) == 0) {
            draw_battery_info(buffer,10,290,white,&bat);
        }

        if (menu_page >= 1) {
            draw_menu_screen(buffer,white,menu_page);

            double free_data = get_available_space_mb("/data");
            double free_tmp  = get_available_space_mb("/tmp");
            char line[64];

            draw_text(buffer,10,240,"Free space ...",white);
            snprintf(line,sizeof(line),"/data: %.2f MB",free_data);
            draw_text(buffer,10,250,line,white);
            snprintf(line,sizeof(line),"/tmp:  %.2f MB",free_tmp);
            draw_text(buffer,10,260,line,white);
        }

        // Flush buffer to screen
        memcpy(fbp, buffer, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);

        char key;
        int k = kbd_read_char(tty_fd,&key);
        if (k == -1) {
            break;
        } else if (k == 1) {
            printf("VHB_KEY: %c\n", key);
            printf("VHB_ASC: %d\n", (unsigned char)key);
            fflush(stdout);

            if (key == '0') {   // jednicka se neda pouzit protoze 1 vraci i klavesa func
                break;
                
            } else if (key == '9') {
                 if (menu_page <= 1) {
                    launch_single_module("telnet.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("PAXGBCold.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("telnet.so");
                }
            } 
       
             else if (key == '8') {
                 if (menu_page <= 1) {
                    launch_L_module("microsfot.so"); // nevracet se z toho do hodin
                   // usleep(500000); 
                    launch_single_module("DOOM.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("pax_mp3radio.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("telnet.so");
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
                    launch_single_module("telnet.so");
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
                    launch_single_module("telnet.so");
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
                    launch_single_module("telnet.so");
                }
            } 
      
      else if (key == '4') {
                 if (menu_page <= 1) {
                    launch_single_module("BadApple.so");
                }
                   if (menu_page == 2) {
                    launch_single_module("tinyterm.so");
                }
                        if (menu_page == 3) {
                    launch_single_module("telnet.so");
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
                    launch_single_module("telnet.so");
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
                    launch_single_module("microsoft.so");
                }
            } 
      
             else if (key == '[') { // key F
                // cyklování menu 1-2-3
                      menu_page++ ;
                      printf("VHB_menuPAGE: %d\n",menu_page);
                      fflush(stdout);
                    if (menu_page > 3) menu_page = 1;
                
		}
		   else if (key == 10 || key == 13) { // green key
                // cyklování menu clock
                    menu_page = (menu_page == 0) ? 1 : 0;
            }
        }

        // Mírná pauza po vykreslení, aby se snížila spotřeba CPU
        usleep(20000); // 20ms

    }

    free(buffer);
    fb_close(fbp,fb_fd);
    kbd_close(tty_fd);
    printf("Konec... Loader\n");
    fflush(stdout);
    return EXIT_SUCCESS;
}
