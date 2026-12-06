#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>

#include "logo.h"
#include "FreeSans15pt8b.h"

// --- KONFIGURACE ---
#define PRINTER_DEVICE "/dev/printer"
#define FB_DEVICE      "/dev/fb"
#define PRN_WIDTH_PX   384
#define PRN_HEIGHT     1100
#define PRN_WIDTH_B    48

// Barvy pro LCD (RGB565)
#define COL_WHITE   0xFFFF
#define COL_CS_BLUE 0x018C
#define COL_CS_RED  0xE800

uint8_t temp_buffer[PRN_HEIGHT][PRN_WIDTH_B];

#define pgm_read_byte(addr) (*(const uint8_t *)(addr))

// --- POMOCNÉ FUNKCE PRO TISKÁRNU ---

void draw_pixel(int x, int y) {
    if (x < 0 || x >= PRN_WIDTH_PX || y < 0 || y >= PRN_HEIGHT) return;
    temp_buffer[y][x / 8] |= (0x80 >> (x % 8)); 
}

// Dekodér UTF-8 pro tvůj GFX font
uint16_t get_utf8_char(const char **str) {
    uint8_t c = (uint8_t)**str;
    if (c < 0x80) { (*str)++; return c; } // ASCII
    
    if ((c & 0xE0) == 0xC0) { // 2-bytové UTF-8
        uint8_t c1 = (uint8_t)*((*str)++);
        uint8_t c2 = (uint8_t)*((*str)++);
        uint32_t unicode = ((c1 & 0x1F) << 6) | (c2 & 0x3F);

        switch(unicode) {
            case 0x00C1: return 0xA1; // Á
            case 0x00E1: return 0xC1; // á
            case 0x010C: return 0xA8; // Č
            case 0x010D: return 0xC8; // č
            case 0x010E: return 0xAF; // Ď
            case 0x010F: return 0xCF; // ď
            case 0x00C9: return 0xA9; // É
            case 0x00E9: return 0xC9; // é
            case 0x011A: return 0xAC; // Ě
            case 0x011B: return 0xCC; // ě
            case 0x00CD: return 0xAD; // Í
            case 0x00ED: return 0xCD; // í
            case 0x0147: return 0xB2; // Ň
            case 0x0148: return 0xD2; // ň
            case 0x00D3: return 0xB3; // Ó
            case 0x00F3: return 0xD3; // ó (OPRAVENO)
            case 0x0158: return 0xB8; // Ř
            case 0x0159: return 0xD8; // ř
            case 0x0160: return 0x89; // Š
            case 0x0161: return 0x99; // š
            case 0x0164: return 0x8B; // Ť
            case 0x0165: return 0x9B; // ť
            case 0x00DA: return 0xBA; // Ú
            case 0x00FA: return 0xDA; // ú
            case 0x016E: return 0xB9; // Ů
            case 0x016F: return 0xD9; // ů
            case 0x00DD: return 0xBD; // Ý
            case 0x00FD: return 0xDD; // ý
            case 0x017D: return 0x8E; // Ž
            case 0x017E: return 0x9E; // ž
            default: return 0x7F; // Neznámý znak
        }
    }
    (*str)++; return 0x7F;
}

int draw_gfx_char(int x, int y, uint16_t c) {
    GFXfont *f = (GFXfont *)&FreeSans15pt8b;
    if (c < f->first || c > f->last) return 0;
    GFXglyph *g = &(((GFXglyph *)f->glyph)[c - f->first]);
    uint8_t *bitmap = f->bitmap;
    uint16_t bo = g->bitmapOffset;
    uint8_t w = g->width, h = g->height, bits = 0, bit = 0;
    for(int yy=0; yy<h; yy++) {
        for (int xx=0; xx<w; xx++) {
            if(!(bit++ & 7)) bits = pgm_read_byte(&bitmap[bo++]);
            if(bits & 0x80) draw_pixel(x + g->xOffset + xx, y + g->yOffset + yy);
            bits <<= 1;
        }
    }
    return g->xAdvance;
}

void draw_text(int x, int y, const char *str) {
    const char *p = str;
    int cx = x;
    while (*p) {
        uint16_t c = get_utf8_char(&p);
        cx += draw_gfx_char(cx, y, c);
    }
}

void draw_text_right(int right_x, int y, const char *str) {
    int total_w = 0;
    GFXfont *f = (GFXfont *)&FreeSans15pt8b;
    const char *p = str;
    while (*p) {
        uint16_t c = get_utf8_char(&p);
        if (c >= f->first && c <= f->last)
            total_w += f->glyph[c - f->first].xAdvance;
    }
    draw_text(right_x - total_w, y, str);
}

// --- HLAVNÍ FUNKCE ---
void _init(void) {
    printf("[ATM] Start LCD + Printer\n");
    fflush(stdout);

    // --- 1. ČÁST: DISPLEJ (Barevné logo) ---
    int fbfd = open(FB_DEVICE, O_RDWR);
    if (fbfd != -1) {
        struct fb_var_screeninfo vinfo;
        ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo);
        size_t sz = vinfo.xres * vinfo.yres * 2;
        unsigned short *fb_ptr = (unsigned short *)mmap(0, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
        
        if (fb_ptr != MAP_FAILED) {
            for(int i=0; i < (vinfo.xres * vinfo.yres); i++) fb_ptr[i] = COL_WHITE;
            int start_x = (vinfo.xres - 256) / 2;
            int start_y = (vinfo.yres - 128) / 2;
            for (int y = 0; y < 128; y++) {
                for (int x = 0; x < 256; x++) {
                    if ((logo_cs[(y * 32) + (x / 8)] >> (7 - (x % 8))) & 1) {
                        uint16_t color = (x > 180) ? COL_CS_RED : COL_CS_BLUE;
                        fb_ptr[(start_x + x) + ((start_y + y) * vinfo.xres)] = color;
                    }
                }
            }
            munmap(fb_ptr, sz);
        }
        close(fbfd);
    }

    // --- 2. ČÁST: TISKÁRNA ---
    memset(temp_buffer, 0, sizeof(temp_buffer));

    // Kreslení loga na tiskárnu
    for (int y = 0; y < 128; y++) {
        for (int x = 0; x < 256; x++) {
            if ((logo_cs[(y * 32) + (x / 8)] >> (7 - (x % 8))) & 1) draw_pixel(x + 64, y);
        }
    }

    int y = 180;
    const int right_edge = 380;

    // Časové a lokační údaje
    draw_text(0, y, "Datum:"); draw_text(120, y, "07.11.2025"); y += 35;
    draw_text(0, y, "Čas:");   draw_text(120, y, "09:27:01"); y += 60;
    
    draw_text(0, y, "Město:");      draw_text_right(right_edge, y, "Milevsko"); y += 35;
    draw_text(0, y, "Ulice:");      draw_text_right(right_edge, y, "Komenského 1189"); y += 35;
    draw_text(0, y, "Umístění:");   draw_text_right(right_edge, y, "Drogerie Teta"); y += 60;

    // Technické údaje karty (TYTO CHYBĚLY)
    draw_text(0, y, "Karta:");       draw_text_right(right_edge, y, "451161XXXXXX5433"); y += 35;
    draw_text(0, y, "Aplikace:");    draw_text_right(right_edge, y, "Visa Debit"); y += 35;
    draw_text(0, y, "ID aplikace:"); draw_text_right(right_edge, y, "A0000031010"); y += 35;
    draw_text(0, y, "Systémový kód:"); draw_text_right(right_edge, y, "0460288"); y += 60;

    // První čára
    for(int i = 0; i < 384; i++) { draw_pixel(i, y); }
    y += 40;

    // Finanční údaje
    draw_text(0, y, "Služba:");    draw_text_right(right_edge, y, "Výběr hotovosti"); y += 50;
    draw_text(0, y, "Částka:");    draw_text_right(right_edge, y, "25 000,00 Kč"); y += 55;
    draw_text(0, y, "Zůstatek:");   draw_text_right(right_edge, y, "1 886 366,78 Kč"); y += 60;

    // Druhá čára
    for(int i = 0; i < 384; i++) { draw_pixel(i, y); }
    y += 50;

    // Patička
    draw_text(70, y, "Infolinka: 277 207 207"); y += 60;
    draw_text(100, y, "Děkujeme Vám"); y += 35;
    draw_text(65, y, "za využití našich služeb."); y += 80;

    // Reklamní patička (CHYBĚLA)
    draw_text(0, y, "Se Standard a Plus účtem"); y += 35;
    draw_text(0, y, "Vás výběr z našich 1500"); y += 35;
    draw_text(0, y, "bankomatů nestojí ani korunu."); y += 180;
    draw_text(0, y, "                 .       "); y += 180;
    // Odeslání do tiskárny
    int total_size = 2 + (PRN_HEIGHT * PRN_WIDTH_B);
    uint8_t *prnbuf = (uint8_t*)malloc(total_size);
    if(prnbuf) {
        memset(prnbuf, 0, total_size);
        prnbuf[0] = 0x04; prnbuf[1] = 0x00;
        for (int i = 0; i < PRN_HEIGHT; i++) {
            memcpy(&prnbuf[2 + (i * 48)], temp_buffer[i], 48);
        }
        int pfd = open(PRINTER_DEVICE, O_WRONLY);
        if (pfd >= 0) {
            write(pfd, prnbuf, total_size);
            fsync(pfd);
            close(pfd);
        }
        free(prnbuf);
    }
    printf("[ATM] Hotovo\n");
    fflush(stdout);
}
