// fb8086tiny.c — 8086tiny (textový) + framebuffer /dev/fb 320×240 RGB565 + klávesnice z /dev/tty0
// MIT license — původní 8086tiny (c) 2013–2014 Adrian Cable. Úpravy: 2025.
// Překlad: gcc -std=gnu99 -O2 -Wall -Wextra -DNO_GRAPHICS -o fb8086tiny fb8086tiny.c char_rom.o



#define _GNU_SOURCE
#define __NO_LONG_DOUBLE_MATH 1
#define __NO_FLOAT128 1
#define __NO_FLOAT64X 1
#define NO_FLOAT128_SUPPORT 1

#include <time.h>
#include <sys/timeb.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
//#include <stdlib.h>
#include <errno.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <sys/select.h>

#define NO_GRAPHICS 1

#define _Float128 double
#define _Float64x double


// ====== FRAMEBUFFER (320×240 RGB565) + FONT ======

#define FB_PATH "/dev/fb"
#define KBD_TTY "/dev/tty0"
#define FBW 320
#define FBH 240
#define FB_BPP 16

    
uint8_t char_rom[256][8] = { // Definice znaku pro kódové body ASCII // Zde byste měli mít správně definované grafické bajty pro jednotlivé znaky 
0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0x00, //the cursor 

0x7E, 0xFF, 0xDB, 0xFF, 0xC3, 0xE7, 0xFF, 0x7E, 0x6C, 0xFE, 0xFE, 0xFE, 0x7C, 0x38, 0x10, 0x00, 0x10, 0x38, 0x7C, 0xFE, 0x7C, 0x38, 0x10, 0x00, 0x38, 0x7C, 0x38, 0xFE, 0xFE, 0x7C, 0x38, 0x7C, 0x10, 0x10, 0x38, 0x7C, 0xFE, 0x7C, 0x38, 0x7C, 0x00, 0x00, 0x18, 0x3C, 0x3C, 0x18, 0x00, 0x00, 0xFF, 0xFF, 0xE7, 0xC3, 0xC3, 0xE7, 0xFF, 0xFF, 0x00, 0x3C, 0x66, 0x42, 0x42, 0x66, 0x3C, 0x00, 0xFF, 0xC3, 0x99, 0xBD, 0xBD, 0x99, 0xC3, 0xFF, 0x0F, 0x07, 0x0F, 0x7D, 0xCC, 0xCC, 0xCC, 0x78, 0x3C, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x7E, 0x18, 0x3F, 0x33, 0x3F, 0x30, 0x30, 0x70, 0xF0, 0xE0, 0x7F, 0x63, 0x7F, 0x63, 0x63, 0x67, 0xE6, 0xC0, 0x99, 0x5A, 0x3C, 0xE7, 0xE7, 0x3C, 0x5A, 0x99, 0x80, 0xE0, 0xF8, 0xFE, 0xF8, 0xE0, 0x80, 0x00, 0x02, 0x0E, 0x3E, 0xFE, 0x3E, 0x0E, 0x02, 0x00, 0x18, 0x3C, 0x7E, 0x18, 0x18, 0x7E, 0x3C, 0x18, 0x66, 0x66, 0x66, 0x66, 0x66, 0x00, 0x66, 0x00, 0x7F, 0xDB, 0xDB, 0x7B, 0x1B, 0x1B, 0x1B, 0x00, 0x3E, 0x63, 0x38, 0x6C, 0x6C, 0x38, 0xCC, 0x78, 0x00, 0x00, 0x00, 0x00, 0x7E, 0x7E, 0x7E, 0x00, 0x18, 0x3C, 0x7E, 0x18, 0x7E, 0x3C, 0x18, 0xFF, 0x18, 0x3C, 0x7E, 0x18, 0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x3C, 0x18, 0x00, 0x00, 0x18, 0x0C, 0xFE, 0x0C, 0x18, 0x00, 0x00, 0x00, 0x30, 0x60, 0xFE, 0x60, 0x30, 0x00, 0x00, 0x00, 0x00, 0xC0, 0xC0, 0xC0, 0xFE, 0x00, 0x00, 0x00, 0x24, 0x66, 0xFF, 0x66, 0x24, 0x00, 0x00, 0x00, 0x18, 0x3C, 0x7E, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x7E, 0x3C, 0x18, 0x00, 0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00, 0x10,0x38,0x38,0x10,0x10,0x00,0x10,0x00, 0x6C,0x6C,0x48,0x00,0x00,0x00,0x00,0x00, 0x00,0x28,0x7C,0x28,0x28,0x7C,0x28,0x00, 0x20,0x38,0x40,0x30,0x08,0x70,0x10,0x00, 0x64,0x64,0x08,0x10,0x20,0x4C,0x4C,0x00, 0x20,0x50,0x50,0x20,0x54,0x48,0x34,0x00, 0x30,0x30,0x20,0x00,0x00,0x00,0x00,0x00, 0x10,0x20,0x20,0x20,0x20,0x20,0x10,0x00, 0x20,0x10,0x10,0x10,0x10,0x10,0x20,0x00, 0x00,0x28,0x38,0x7C,0x38,0x28,0x00,0x00, 0x00,0x10,0x10,0x7C,0x10,0x10,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x60,0x60,0x40, 0x00,0x00,0x00,0x78,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x30,0x30,0x00, 0x00,0x04,0x08,0x10,0x20,0x40,0x00,0x00, 0x38,0x44,0x4C,0x54,0x64,0x44,0x38,0x00, 0x10,0x30,0x10,0x10,0x10,0x10,0x38,0x00, 0x38,0x44,0x04,0x18,0x20,0x40,0x7C,0x00, 0x38,0x44,0x04,0x38,0x04,0x44,0x38,0x00, 0x08,0x18,0x28,0x48,0x7C,0x08,0x08,0x00, 0x7C,0x40,0x40,0x78,0x04,0x44,0x38,0x00, 0x18,0x20,0x40,0x78,0x44,0x44,0x38,0x00, 0x7C,0x04,0x08,0x10,0x20,0x20,0x20,0x00, 0x38,0x44,0x44,0x38,0x44,0x44,0x38,0x00, 0x38,0x44,0x44,0x3C,0x04,0x08,0x30,0x00, 0x00,0x00,0x60,0x60,0x00,0x60,0x60,0x00, 0x00,0x00,0x30,0x30,0x00,0x30,0x30,0x20, 0x08,0x10,0x20,0x40,0x20,0x10,0x08,0x00, 0x00,0x00,0x7C,0x00,0x00,0x7C,0x00,0x00, 0x20,0x10,0x08,0x04,0x08,0x10,0x20,0x00, 0x38,0x44,0x04,0x18,0x10,0x00,0x10,0x00, 0x38,0x44,0x5C,0x54,0x5C,0x40,0x38,0x00, 0x38,0x44,0x44,0x44,0x7C,0x44,0x44,0x00, 0x78,0x44,0x44,0x78,0x44,0x44,0x78,0x00, 0x38,0x44,0x40,0x40,0x40,0x44,0x38,0x00, 0x78,0x44,0x44,0x44,0x44,0x44,0x78,0x00, 0x7C,0x40,0x40,0x78,0x40,0x40,0x7C,0x00, 0x7C,0x40,0x40,0x78,0x40,0x40,0x40,0x00, 0x38,0x44,0x40,0x5C,0x44,0x44,0x3C,0x00, 0x44,0x44,0x44,0x7C,0x44,0x44,0x44,0x00, 0x38,0x10,0x10,0x10,0x10,0x10,0x38,0x00, 0x04,0x04,0x04,0x04,0x44,0x44,0x38,0x00, 0x44,0x48,0x50,0x60,0x50,0x48,0x44,0x00, 0x40,0x40,0x40,0x40,0x40,0x40,0x7C,0x00, 0x44,0x6C,0x54,0x44,0x44,0x44,0x44,0x00, 0x44,0x64,0x54,0x4C,0x44,0x44,0x44,0x00, 0x38,0x44,0x44,0x44,0x44,0x44,0x38,0x00, 0x78,0x44,0x44,0x78,0x40,0x40,0x40,0x00, 0x38,0x44,0x44,0x44,0x54,0x48,0x34,0x00, 0x78,0x44,0x44,0x78,0x48,0x44,0x44,0x00, 0x38,0x44,0x40,0x38,0x04,0x44,0x38,0x00, 0x7C,0x10,0x10,0x10,0x10,0x10,0x10,0x00, 0x44,0x44,0x44,0x44,0x44,0x44,0x38,0x00, 0x44,0x44,0x44,0x44,0x44,0x28,0x10,0x00, 0x44,0x44,0x54,0x54,0x54,0x54,0x28,0x00, 0x44,0x44,0x28,0x10,0x28,0x44,0x44,0x00, 0x44,0x44,0x44,0x28,0x10,0x10,0x10,0x00, 0x78,0x08,0x10,0x20,0x40,0x40,0x78,0x00, 0x38,0x20,0x20,0x20,0x20,0x20,0x38,0x00, 0x00,0x40,0x20,0x10,0x08,0x04,0x00,0x00, 0x38,0x08,0x08,0x08,0x08,0x08,0x38,0x00, 0x10,0x28,0x44,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFC, 0x30,0x30,0x10,0x00,0x00,0x00,0x00,0x00, 0x00,0x00,0x38,0x04,0x3C,0x44,0x3C,0x00, 0x40,0x40,0x78,0x44,0x44,0x44,0x78,0x00, 0x00,0x00,0x38,0x44,0x40,0x44,0x38,0x00, 0x04,0x04,0x3C,0x44,0x44,0x44,0x3C,0x00, 0x00,0x00,0x38,0x44,0x78,0x40,0x38,0x00, 0x18,0x20,0x20,0x78,0x20,0x20,0x20,0x00, 0x00,0x00,0x3C,0x44,0x44,0x3C,0x04,0x38, 0x40,0x40,0x70,0x48,0x48,0x48,0x48,0x00, 0x10,0x00,0x10,0x10,0x10,0x10,0x18,0x00, 0x08,0x00,0x18,0x08,0x08,0x08,0x48,0x30, 0x40,0x40,0x48,0x50,0x60,0x50,0x48,0x00, 0x10,0x10,0x10,0x10,0x10,0x10,0x18,0x00, 0x00,0x00,0x68,0x54,0x54,0x44,0x44,0x00, 0x00,0x00,0x70,0x48,0x48,0x48,0x48,0x00, 0x00,0x00,0x38,0x44,0x44,0x44,0x38,0x00, 0x00,0x00,0x78,0x44,0x44,0x44,0x78,0x40, 0x00,0x00,0x3C,0x44,0x44,0x44,0x3C,0x04, 0x00,0x00,0x58,0x24,0x20,0x20,0x70,0x00, 0x00,0x00,0x38,0x40,0x38,0x04,0x38,0x00, 0x00,0x20,0x78,0x20,0x20,0x28,0x10,0x00, 0x00,0x00,0x48,0x48,0x48,0x58,0x28,0x00, 0x00,0x00,0x44,0x44,0x44,0x28,0x10,0x00, 0x00,0x00,0x44,0x44,0x54,0x7C,0x28,0x00, 0x00,0x00,0x48,0x48,0x30,0x48,0x48,0x00, 0x00,0x00,0x48,0x48,0x48,0x38,0x10,0x60, 0x00,0x00,0x78,0x08,0x30,0x40,0x78,0x00, 0x18,0x20,0x20,0x60,0x20,0x20,0x18,0x00, 0x10,0x10,0x10,0x00,0x10,0x10,0x10,0x00, 0x30,0x08,0x08,0x0C,0x08,0x08,0x30,0x00, 0x28,0x50,0x00,0x00,0x00,0x00,0x00,0x00, 0x38,0x7C,0x7C,0x7C,0x7C,0x7C,0x38,0x00 };
    


static int fb_fd = -1, kbd_fd = -1;
static uint16_t *fb = NULL;
static size_t fb_size = 0;
static struct fb_var_screeninfo fb_vinfo;
static struct termios kbd_saved;

static int cursor_x = 0, cursor_y = 0; // v pixelech
static const int glyph_w = 8, glyph_h = 8;
static const int line_h  = 10;         // 8px text + 2px mezera
static const int col_w   = 8;
static uint16_t col_fg, col_bg;

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

static void fb_clear(uint16_t c) {
    if (!fb) return;
    for (int y = 0; y < FBH; ++y) {
        uint16_t *row = fb + y * FBW;
        for (int x = 0; x < FBW; ++x) row[x] = c;
    }
}

static void fb_scroll_up(int pixels) {
    if (!fb || pixels <= 0 || pixels >= FBH) { fb_clear(col_bg); cursor_y = 0; return; }
    memmove(fb, fb + pixels * FBW, (FBH - pixels) * FBW * 2);
    // vyplnit spodní pás pozadím
    for (int y = FBH - pixels; y < FBH; ++y) {
        uint16_t *row = fb + y * FBW;
        for (int x = 0; x < FBW; ++x) row[x] = col_bg;
    }
}

static void fb_draw_char(int px, int py, unsigned char ch, uint16_t fg, uint16_t bg) {
    const uint8_t *g = char_rom[ch];
    for (int r = 0; r < glyph_h; ++r) {
        if ((py + r) < 0 || (py + r) >= FBH) continue;
        uint8_t bits = g[r];
        for (int c = 0; c < glyph_w; ++c) {
            int x = px + c;
            if (x < 0 || x >= FBW) continue;
            // 🧭 změna tady — testujeme bit zleva (nejvyšší bit první)
            uint16_t col = (bits & (1 << (7 - c))) ? fg : bg;
            fb[(py + r) * FBW + x] = col;
        }
    }
}


static void fb_putc(unsigned char ch) {
    if (ch == '\r') { cursor_x = 0; return; }
    if (ch == '\n') { cursor_x = 0; cursor_y += line_h; goto check_scroll; }
    if (ch == '\t') { int nx = ((cursor_x / (col_w*4))+1)*(col_w*4); cursor_x = nx; goto wrap; }

    fb_draw_char(cursor_x, cursor_y, ch, col_fg, col_bg);
    cursor_x += col_w;

wrap:
    if (cursor_x + col_w > FBW) { cursor_x = 0; cursor_y += line_h; }
check_scroll:
    if (cursor_y + glyph_h > FBH) { fb_scroll_up(line_h); cursor_y = FBH - line_h; }
}

static void fb_write(const char *s) {
    for (; *s; ++s) fb_putc((unsigned char)*s);
}

static int fb_open_and_init(void) {
    fb_fd = open(FB_PATH, O_RDWR);
    if (fb_fd < 0) { perror("open /dev/fb"); return -1; }
    struct fb_fix_screeninfo finfo;
    if (ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo) < 0 ||
        ioctl(fb_fd, FBIOGET_VSCREENINFO, &fb_vinfo) < 0) {
        perror("FBIOGET_*");
        close(fb_fd); fb_fd = -1; return -1;
    }
    // Necháme HW jak je, ale budeme kreslit do horního 320×240 okna.
    fb_size = finfo.line_length * fb_vinfo.yres;
    fb = (uint16_t*)mmap(NULL, fb_size, PROT_READ|PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb == MAP_FAILED) {
        perror("mmap fb"); fb = NULL; close(fb_fd); fb_fd = -1; return -1;
    }
    // barvy
    col_fg = rgb565(255,255,255);
    col_bg = rgb565(0,0,0);
    // vyčistit jen naší oblast 320×240
    for (int y = 0; y < FBH; ++y) {
        uint16_t *row = fb + y * FBW;
        for (int x = 0; x < FBW; ++x) row[x] = col_bg;
    }
    return 0;
}

static void fb_close_all(void) {
    if (kbd_fd >= 0) {
        tcsetattr(kbd_fd, TCSANOW, &kbd_saved);
        close(kbd_fd);
        kbd_fd = -1;
    }
    if (fb && fb_fd >= 0) {
        munmap(fb, fb_size);
        fb = NULL;
    }
    if (fb_fd >= 0) { close(fb_fd); fb_fd = -1; }
}

// ====== KLÁVESNICE (RAW z /dev/tty0) → emulované INT 7 ======

static int kbd_open_raw(void) {
    kbd_fd = open(KBD_TTY, O_RDONLY | O_NONBLOCK);
    if (kbd_fd < 0) { perror("open keyboard /dev/tty0"); return -1; }
    struct termios t; 
    if (tcgetattr(kbd_fd, &kbd_saved) == 0) {
        t = kbd_saved; cfmakeraw(&t);
        tcsetattr(kbd_fd, TCSANOW, &t);
    }
    return 0;
}

// ====== 8086tiny jádro (NO_GRAPHICS varianta) ======
// — přeneseno a mírně upraveno: žádné SDL, výstup přes fb_putc v 0F 00 PUTCHAR_AL —

#define IO_PORT_COUNT 0x10000
#define RAM_SIZE 0x10FFF0
#define REGS_BASE 0xF0000
#define VIDEO_RAM_SIZE 0x10000

#ifndef GRAPHICS_UPDATE_DELAY
#define GRAPHICS_UPDATE_DELAY 360000
#endif
#define KEYBOARD_TIMER_UPDATE_DELAY 20000

// 16-bit registry
#define REG_AX 0
#define REG_CX 1
#define REG_DX 2
#define REG_BX 3
#define REG_SP 4
#define REG_BP 5
#define REG_SI 6
#define REG_DI 7
#define REG_ES 8
#define REG_CS 9
#define REG_SS 10
#define REG_DS 11
#define REG_ZERO 12
#define REG_SCRATCH 13

// 8-bit registry
#define REG_AL 0
#define REG_AH 1
#define REG_CL 2
#define REG_CH 3
#define REG_DL 4
#define REG_DH 5
#define REG_BL 6
#define REG_BH 7

// Flags
#define FLAG_CF 40
#define FLAG_PF 41
#define FLAG_AF 42
#define FLAG_ZF 43
#define FLAG_SF 44
#define FLAG_TF 45
#define FLAG_IF 46
#define FLAG_DF 47
#define FLAG_OF 48

// Tabulky v BIOSu
#define TABLE_XLAT_OPCODE 8
#define TABLE_XLAT_SUBFUNCTION 9
#define TABLE_STD_FLAGS 10
#define TABLE_PARITY_FLAG 11
#define TABLE_BASE_INST_SIZE 12
#define TABLE_I_W_SIZE 13
#define TABLE_I_MOD_SIZE 14
#define TABLE_COND_JUMP_DECODE_A 15
#define TABLE_COND_JUMP_DECODE_B 16
#define TABLE_COND_JUMP_DECODE_C 17
#define TABLE_COND_JUMP_DECODE_D 18
#define TABLE_FLAGS_BITFIELDS 19

#define FLAGS_UPDATE_SZP 1
#define FLAGS_UPDATE_AO_ARITH 2
#define FLAGS_UPDATE_OC_LOGIC 4

// Reinterpret cast
//#define CAST(type, expr) (*(type *)&(expr))
#define CAST(a) *(typeof(a) *)&

#define TOP_BIT (8*(i_w + 1))

// mem/register helpers
#define GET_REG_ADDR(reg_id) (REGS_BASE + (i_w ? 2*(reg_id) : 2*(reg_id) + ((reg_id)/4 & 7)))
#define SEGREG(reg_seg,reg_ofs,op) (16 * regs16[reg_seg] + (unsigned short)(op regs16[reg_ofs]))
#define SIGN_OF(a) (1 & (i_w ? CAST(short)a : a) >> (TOP_BIT - 1))

#define R_M_OP(dest,op,src) (i_w ? (op_dest = CAST(unsigned short)dest, op_result = CAST(unsigned short)dest op (op_source = CAST(unsigned short)src)) \
                                 : (op_dest = dest, op_result = dest op (op_source = CAST(unsigned char)src)))
#define MEM_OP(dest,op,src) R_M_OP(mem[dest],op,mem[src])
#define OP(op) MEM_OP(op_to_addr,op,op_from_addr)
#define INDEX_INC(reg_id) (regs16[reg_id] -= (2 * regs8[FLAG_DF] - 1)*(i_w + 1))
#define R_M_PUSH(a) (i_w = 1, R_M_OP(mem[SEGREG(REG_SS, REG_SP, --)], =, a))
#define R_M_POP(a) (i_w = 1, regs16[REG_SP] += 2, R_M_OP(a, =, mem[SEGREG(REG_SS, REG_SP, -2+)]))
#define OPCODE ;break; case
#define OPCODE_CHAIN ; case

#define DECODE_RM_REG scratch2_uint = 4 * !i_mod, \
    op_to_addr = rm_addr = i_mod < 3 ? SEGREG(seg_override_en ? seg_override : bios_table_lookup[scratch2_uint + 3][i_rm], bios_table_lookup[scratch2_uint][i_rm], regs16[bios_table_lookup[scratch2_uint + 1][i_rm]] + bios_table_lookup[scratch2_uint + 2][i_rm] * i_data1+) : GET_REG_ADDR(i_rm), \
    op_from_addr = GET_REG_ADDR(i_reg), \
    i_d && (scratch_uint = op_from_addr, op_from_addr = rm_addr, op_to_addr = scratch_uint)

// Globální stav emulátoru
static unsigned char mem[RAM_SIZE], io_ports[IO_PORT_COUNT], *opcode_stream, *regs8, i_rm, i_w, i_reg, i_mod, i_mod_size, i_d, i_reg4bit, raw_opcode_id, xlat_opcode_id, extra, rep_mode, seg_override_en, rep_override_en, trap_flag, int8_asap, scratch_uchar, io_hi_lo, *vid_mem_base, spkr_en, bios_table_lookup[20][256];
static unsigned short *regs16, reg_ip, seg_override, file_index, wave_counter;
static unsigned int op_source, op_dest, rm_addr, op_to_addr, op_from_addr, i_data0, i_data1, i_data2, scratch_uint, scratch2_uint, inst_counter, set_flags_type, GRAPHICS_X=320, GRAPHICS_Y=200, pixel_colors[16], vmem_ctr;
static int op_result, disk[3], scratch_int;
static time_t clock_buf;
static struct timeb ms_clock;

static char set_CF(int new_CF) { return regs8[FLAG_CF] = !!new_CF; }
static char set_AF(int new_AF) { return regs8[FLAG_AF] = !!new_AF; }
static char set_OF(int new_OF) { return regs8[FLAG_OF] = !!new_OF; }

static char set_AF_OF_arith(void) {
    set_AF((op_source ^= op_dest ^ op_result) & 0x10);
    if (op_result == op_dest) return set_OF(0);
    return set_OF(1 & (regs8[FLAG_CF] ^ op_source >> (TOP_BIT - 1)));
}

static void make_flags(void) {
    scratch_uint = 0xF002;
    for (int i = 9; i--;) scratch_uint += regs8[FLAG_CF + i] << bios_table_lookup[TABLE_FLAGS_BITFIELDS][i];
}
static void set_flags(int new_flags) {
    for (int i = 9; i--;) regs8[FLAG_CF + i] = !!(1 << bios_table_lookup[TABLE_FLAGS_BITFIELDS][i] & new_flags);
}
static void set_opcode(unsigned char opcode) {
    xlat_opcode_id = bios_table_lookup[TABLE_XLAT_OPCODE][raw_opcode_id = opcode];
    extra = bios_table_lookup[TABLE_XLAT_SUBFUNCTION][opcode];
    i_mod_size = bios_table_lookup[TABLE_I_MOD_SIZE][opcode];
    set_flags_type = bios_table_lookup[TABLE_STD_FLAGS][opcode];
}



static char pc_interrupt(unsigned char interrupt_num)
{
    // ---- FAST-PATH: INT 10h (video teletype) & INT 16h (klávesnice) ----
    if (interrupt_num == 0x10) {
        // AH určuje službu
        switch (regs8[REG_AH]) {
            case 0x0E: {
                // Teletype output – AL = znak
                unsigned char ch = regs8[REG_AL];
                if (ch == '\r' || ch == '\n' || ch == '\t' || (ch >= 32 && ch < 127))
                    fb_putc(ch);
                else
                    ; // ignoruj netisknutelné
                // typicky BIOS posouvá kurzor – my to děláme ve fb_putc
                return 0; // hotovo, není třeba skákat do vektoru
            }
            // případně později doplníme 0x06/0x02 atd.
        }
    } else if (interrupt_num == 0x16) {
        // Klávesnice: AH=00h (Get keystroke), AH=01h (Check keystroke)
        // Jednoduchý pufr: 0x4A6 (už ho používáš pro raw TTY)
        unsigned char ah = regs8[REG_AH];
        if (ah == 0x01) {
            // Check keystroke – ZF=1 pokud NIC
            if (mem[0x4A6]) {
                regs8[FLAG_ZF] = 0;
                // AL = znak (nebereme z bufferu, jen peek)
                regs8[REG_AL] = mem[0x4A6];
            } else {
                regs8[FLAG_ZF] = 1;
            }
            return 0;
        } else if (ah == 0x00) {
            // Get keystroke – pokud nic, vrať ZF=1, AL=0 (neblokujeme)
            if (mem[0x4A6]) {
                regs8[REG_AL] = mem[0x4A6];
                mem[0x4A6] = 0; // consume
                regs8[FLAG_ZF] = 0;
            } else {
                regs8[REG_AL] = 0;
                regs8[FLAG_ZF] = 1;
            }
            return 0;
        }
        // ostatní služby zatím propustíme do BIOSu
    }

    // ---- původní cesta (skok na vektor) ----
    set_opcode(0xCD); // Decode like INT

    make_flags();
    R_M_PUSH(scratch_uint);
    R_M_PUSH(regs16[REG_CS]);
    R_M_PUSH(reg_ip);
    MEM_OP(REGS_BASE + 2 * REG_CS, =, 4 * interrupt_num + 2);
    R_M_OP(reg_ip, =, mem[4 * interrupt_num]);

    return regs8[FLAG_TF] = regs8[FLAG_IF] = 0;
}


static int AAA_AAS(char which_operation) {
    return (regs16[REG_AX] += 262 * which_operation*set_AF(set_CF(((regs8[REG_AL] & 0x0F) > 9) || regs8[FLAG_AF])), regs8[REG_AL] &= 0x0F);
}

// ====== _init(): připojí FB + KBD, nahraje BIOS/FD, spustí smyčku ======

__attribute__((constructor))
static void _init(void) {
    setvbuf(stderr, NULL, _IONBF, 0);
    fprintf(stderr, "[fb8086tiny] === START ===\n");

    if (fb_open_and_init() < 0) {
        fprintf(stderr, "[fb8086tiny] [ERR1] Framebuffer nelze inicializovat\n");
        return;
    }
    if (kbd_open_raw() < 0) {
        fprintf(stderr, "[fb8086tiny] [WARN] Klavesnice /dev/tty0 nelze otevrit (pokracuji bez ni)\n");
    }

    fb_write("Inicializace framebufferu OK\n");
    fprintf(stderr, "[fb8086tiny] [DBG] Framebuffer inicializovan (%dx%d)\n", FBW, FBH);

    // --- příprava argumentů ---
    char *argvv[] = { "fb8086tiny", "bios", "fd.img", NULL };
    char **argv = argvv;
    int argc = 3;

    fb_write("Pripravuji registry a pamet...\n");
    regs16 = (unsigned short *)(regs8 = mem + REGS_BASE);
    regs16[REG_CS] = 0xF000;
    regs8[FLAG_TF] = 0;
    regs8[REG_DL] = ((argc > 3) && (*argv[3] == '@')) ? argv[3]++, 0x80 : 0;
    fprintf(stderr, "[fb8086tiny] [DBG] Pamet nastavena, CS=%04X\n", regs16[REG_CS]);

    // --- otevření BIOSu + diskety ---
    fb_write("Nacitam BIOS a disketu...\n");
    for (file_index = 3; file_index;)
        disk[--file_index] = *++argv ? open(*argv, O_RDONLY) : 0;

    if (disk[2] <= 0) {
        fb_write("Chyba: BIOS soubor 'bios' nelze otevrit.\n");
        fprintf(stderr, "[fb8086tiny] [ERR2] BIOS soubor se nepodarilo otevrit\n");
        fb_close_all();
        return;
    }

    // zjištění délky HD
    CAST(unsigned)regs16[REG_AX] = *disk ? lseek(*disk, 0, SEEK_END) >> 9 : 0;
    lseek(*disk, 0, SEEK_SET);

    fprintf(stderr, "[fb8086tiny] [DBG] BIOS FD=%d HD size=%u sektorů\n",
            disk[2], regs16[REG_AX]);

    // --- načtení BIOSu ---
    fb_write("Nacitam BIOS do pameti...\n");
    ssize_t bios_size = read(disk[2], regs8 + (reg_ip = 0x100), 0xFF00);
    if (bios_size <= 0) {
        fprintf(stderr, "[fb8086tiny] [ERR3] BIOS read selhal (%ld)\n", bios_size);
        fb_write("Chyba pri cteni BIOSu!\n");
        fb_close_all();
        return;
    }
    fprintf(stderr, "[fb8086tiny] [DBG] BIOS nacten (%ld bajtu)\n", bios_size);

    // --- dekódovací tabulky ---
    fb_write("Nacitam dekodovaci tabulky...\n");
    for (int i = 0; i < 20; i++) {
        unsigned short base = regs16[0x81 + i];
        for (int j = 0; j < 256; j++)
            bios_table_lookup[i][j] = regs8[base + j];
    }
    fprintf(stderr, "[fb8086tiny] [DBG] BIOS tabulky nacteny\n");

    fb_write("Inicializace 8086 emulatoru — OK\n");
    fprintf(stderr, "[fb8086tiny] [DBG] Spoustim hlavni smycku...\n");

    // --- hlavní smyčka instrukcí ---
    unsigned long step = 0;
    fb_write("Inicializace 8086 emulatoru (STEP 1)\n");
    fprintf(stderr, "[CPU] === Spoustim hlavní smycku (STEP 1) ===\n");

    for (unsigned long step = 0; step < 2000; step++) {

        opcode_stream = mem + 16 * regs16[REG_CS] + reg_ip;
        uint8_t opcode = *opcode_stream;

        if (step % 500000 == 0)
            fprintf(stderr, "[CPU] STEP=%lu CS:IP=%04X:%04X OPC=%02X\n",
                    step, regs16[REG_CS], reg_ip, opcode);

               switch (opcode) {

        // === MOV ===
        case 0xB0 ... 0xB7: { // MOV reg8, imm8
            uint8_t reg = opcode & 7;
            regs8[reg] = opcode_stream[1];
            reg_ip += 2;
            break;
        }

        case 0xB8 ... 0xBF: { // MOV reg16, imm16
            uint8_t reg = opcode & 7;
            regs16[reg] = opcode_stream[1] | (opcode_stream[2] << 8);
            reg_ip += 3;
            break;
        }

        // === PUSH / POP ===
        case 0x50 ... 0x57: { // PUSH reg16
            uint8_t reg = opcode & 7;
            regs16[REG_SP] -= 2;
            uint32_t addr = 16 * regs16[REG_SS] + regs16[REG_SP];
            mem[addr] = regs16[reg] & 0xFF;
            mem[addr + 1] = regs16[reg] >> 8;
            reg_ip++;
            break;
        }

        case 0x58 ... 0x5F: { // POP reg16
            uint8_t reg = opcode & 7;
            uint32_t addr = 16 * regs16[REG_SS] + regs16[REG_SP];
            regs16[reg] = mem[addr] | (mem[addr + 1] << 8);
            regs16[REG_SP] += 2;
            reg_ip++;
            break;
        }

        // === ARITMETIKA ===
        case 0x04: { // ADD AL, imm8
            uint8_t val = opcode_stream[1];
            regs8[REG_AL] += val;
            regs8[FLAG_ZF] = (regs8[REG_AL] == 0);
            regs8[FLAG_SF] = regs8[REG_AL] & 0x80;
            reg_ip += 2;
            break;
        }

        case 0x05: { // ADD AX, imm16
            uint16_t val = opcode_stream[1] | (opcode_stream[2] << 8);
            regs16[REG_AX] += val;
            regs8[FLAG_ZF] = (regs16[REG_AX] == 0);
            regs8[FLAG_SF] = regs16[REG_AX] & 0x8000;
            reg_ip += 3;
            break;
        }

        case 0x2C: { // SUB AL, imm8
            uint8_t val = opcode_stream[1];
            uint8_t res = regs8[REG_AL] - val;
            regs8[REG_AL] = res;
            regs8[FLAG_ZF] = (res == 0);
            regs8[FLAG_SF] = res & 0x80;
            reg_ip += 2;
            break;
        }

        case 0x2D: { // SUB AX, imm16
            uint16_t val = opcode_stream[1] | (opcode_stream[2] << 8);
            regs16[REG_AX] -= val;
            regs8[FLAG_ZF] = (regs16[REG_AX] == 0);
            regs8[FLAG_SF] = regs16[REG_AX] & 0x8000;
            reg_ip += 3;
            break;
        }

        case 0x3C: { // CMP AL, imm8
            uint8_t val = opcode_stream[1];
            uint8_t res = regs8[REG_AL] - val;
            regs8[FLAG_ZF] = (res == 0);
            regs8[FLAG_SF] = res & 0x80;
            reg_ip += 2;
            break;
        }

        case 0x3D: { // CMP AX, imm16
            uint16_t val = opcode_stream[1] | (opcode_stream[2] << 8);
            uint16_t res = regs16[REG_AX] - val;
            regs8[FLAG_ZF] = (res == 0);
            regs8[FLAG_SF] = res & 0x8000;
            reg_ip += 3;
            break;
        }

        // === LOGIKA ===
        case 0x24: { // AND AL, imm8
            regs8[REG_AL] &= opcode_stream[1];
            regs8[FLAG_ZF] = (regs8[REG_AL] == 0);
            reg_ip += 2;
            break;
        }

        case 0x25: { // AND AX, imm16
            regs16[REG_AX] &= opcode_stream[1] | (opcode_stream[2] << 8);
            regs8[FLAG_ZF] = (regs16[REG_AX] == 0);
            reg_ip += 3;
            break;
        }

        case 0x0C: { // OR AL, imm8
            regs8[REG_AL] |= opcode_stream[1];
            regs8[FLAG_ZF] = (regs8[REG_AL] == 0);
            reg_ip += 2;
            break;
        }

        case 0x0D: { // OR AX, imm16
            regs16[REG_AX] |= opcode_stream[1] | (opcode_stream[2] << 8);
            regs8[FLAG_ZF] = (regs16[REG_AX] == 0);
            reg_ip += 3;
            break;
        }

        case 0x34: { // XOR AL, imm8
            regs8[REG_AL] ^= opcode_stream[1];
            regs8[FLAG_ZF] = (regs8[REG_AL] == 0);
            reg_ip += 2;
            break;
        }

        case 0x35: { // XOR AX, imm16
            regs16[REG_AX] ^= opcode_stream[1] | (opcode_stream[2] << 8);
            regs8[FLAG_ZF] = (regs16[REG_AX] == 0);
            reg_ip += 3;
            break;
        }

        // === SKOKY ===
        case 0xEB: { // JMP short
            int8_t rel = (int8_t)opcode_stream[1];
            reg_ip += 2 + rel;
            break;
        }

        case 0xE9: { // JMP near
            int16_t rel = opcode_stream[1] | (opcode_stream[2] << 8);
            reg_ip += 3 + rel;
            break;
        }

        case 0x74: { // JE/JZ short
            int8_t rel = (int8_t)opcode_stream[1];
            reg_ip += (regs8[FLAG_ZF]) ? (2 + rel) : 2;
            break;
        }

        case 0x75: { // JNE/JNZ short
            int8_t rel = (int8_t)opcode_stream[1];
            reg_ip += (!regs8[FLAG_ZF]) ? (2 + rel) : 2;
            break;
        }

        case 0x7C: { // JL
            int8_t rel = (int8_t)opcode_stream[1];
            reg_ip += (regs8[FLAG_SF] != regs8[FLAG_OF]) ? (2 + rel) : 2;
            break;
        }

        case 0x7D: { // JGE
            int8_t rel = (int8_t)opcode_stream[1];
            reg_ip += (regs8[FLAG_SF] == regs8[FLAG_OF]) ? (2 + rel) : 2;
            break;
        }

        // === CALL / RET ===
        case 0xE8: { // CALL near
            int16_t rel = opcode_stream[1] | (opcode_stream[2] << 8);
            regs16[REG_SP] -= 2;
            uint32_t addr = 16 * regs16[REG_SS] + regs16[REG_SP];
            mem[addr] = (reg_ip + 3) & 0xFF;
            mem[addr + 1] = (reg_ip + 3) >> 8;
            reg_ip += 3 + rel;
            break;
        }

        case 0xC3: { // RET
            uint32_t addr = 16 * regs16[REG_SS] + regs16[REG_SP];
            reg_ip = mem[addr] | (mem[addr + 1] << 8);
            regs16[REG_SP] += 2;
            break;
        }

        // === INT ===
        case 0xCD: {
            uint8_t intnum = opcode_stream[1];
            pc_interrupt(intnum);
            reg_ip += 2;
            break;
        }

        // === MISC ===
        case 0x90: // NOP
            reg_ip++;
            break;

        case 0xF4: // HLT
            fprintf(stderr, "[CPU] HLT dosažen, konec.\n");
            goto end_cpu;

        default:
            fprintf(stderr, "[CPU] Neznama instrukce 0x%02X na %04X:%04X\n",
                    opcode, regs16[REG_CS], reg_ip);
            reg_ip++;
            break;
        }


    }

end_cpu:
    fb_write("\n[fb8086tiny] STEP1 ukoncen\n");
    fb_close_all();


    fb_write("\n[fb8086tiny] Emulace ukoncena\n");
    fprintf(stderr, "[fb8086tiny] === KONEC ===\n");

    fb_close_all();
}


