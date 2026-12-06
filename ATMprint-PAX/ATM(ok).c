#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

#include "logo.h"
#include "FreeSans15pt8b.h"

#define PRINTER_DEVICE "/dev/printer"
#define PRN_WIDTH_BYTES 48         
#define CONTENT_WIDTH_BYTES 48     
#define IMG_HEIGHT 1100 // Delší pro celou účtenku             

uint8_t temp_buffer[IMG_HEIGHT][CONTENT_WIDTH_BYTES];

#define pgm_read_byte(addr) (*(const uint8_t *)(addr))

void draw_pixel(int x, int y) {
    if (x < 0 || x >= 384 || y < 0 || y >= IMG_HEIGHT) return;
    temp_buffer[y][x / 8] |= (0x80 >> (x % 8)); 
}

void draw_full_logo() {
    int offset_x = 64; // Vycentrování loga (384-256)/2
    for (int y = 0; y < 128; y++) {
        for (int x = 0; x < 256; x++) {
            if ((logo_cs[(y * 32) + (x / 8)] >> (7 - (x % 8))) & 1) draw_pixel(x + offset_x, y); 
        }
    }
}

int draw_gfx_char(int x, int y, uint16_t c) {
    GFXfont *gfxFont = (GFXfont *)&FreeSans15pt8b;
    if (c < gfxFont->first || c > gfxFont->last) return 0;
    GFXglyph *glyph = &(((GFXglyph *)gfxFont->glyph)[c - gfxFont->first]);
    uint8_t  *bitmap = gfxFont->bitmap;
    uint16_t bo = glyph->bitmapOffset;
    uint8_t  w  = glyph->width, h = glyph->height;
    int8_t   xo = glyph->xOffset, yo = glyph->yOffset;
    uint8_t  xx, yy, bits = 0, bit = 0;

    for(yy=0; yy<h; yy++) {
        for (xx=0; xx<w; xx++) {
            if(!(bit++ & 7)) bits = pgm_read_byte(&bitmap[bo++]);
            if(bits & 0x80) draw_pixel(x + xo + xx, y + yo + yy);
            bits <<= 1;
        }
    }
    return glyph->xAdvance;
}

void draw_text(int x, int y, const char *str) {
    int cx = x;
    while (*str) {
        unsigned char c = (unsigned char)*str++;
        cx += draw_gfx_char(cx, y, c);
    }
}

// Funkce pro zarovnání textu doprava
void draw_text_right(int right_x, int y, const char *str) {
    int total_w = 0;
    GFXfont *gfxFont = (GFXfont *)&FreeSans15pt8b;
    for(int i=0; str[i]; i++) {
        unsigned char c = (unsigned char)str[i];
        total_w += gfxFont->glyph[c - gfxFont->first].xAdvance;
    }
    draw_text(right_x - total_w, y, str);
}
    
    
    void _init(void) {
    printf("--- GENERUJI REPLIKU START ---\n"); fflush(stdout);
    memset(temp_buffer, 0, sizeof(temp_buffer));

    draw_full_logo();

    int y = 180; 
    const int col2 = 210;
    const int right_edge = 380; // Posunuto víc doprava, když tiskárna má 384

    // Řádek: Datum a Bankomat - START X = 0 (úplně vlevo)
    draw_text(0, y, "Datum:"); draw_text(120, y, "07.11.2025");
   // draw_text(col2, y, "Bankomat:"); draw_text_right(right_edge, y, "2711");
    y += 35;

    // Řádek: Čas a Transakce
    draw_text(0, y, "Cas:"); draw_text(120, y, "09:27:01");
    //draw_text(col2, y, "Transakce:"); draw_text_right(right_edge, y, "1191");
    y += 60;

    // Adresa - Všechno na nulu
    draw_text(0, y, "M\xCCsto:"); draw_text(120, y, "Milevsko"); y += 35;
    draw_text(0, y, "Ulice:"); draw_text(120, y, "Komensk\xC9ho 1189"); y += 35;
    draw_text(0, y, "Um\xCDst\xCCn\xCD:"); draw_text(120, y, "Drogerie Teta"); y += 60;

    // Technické údaje
    draw_text(0, y, "Karta:"); draw_text(150, y, "Franta Cihlář"); y += 35;
    draw_text(0, y, "Aplikace:"); draw_text(150, y, "Visa Debil"); y += 35;
    draw_text(0, y, "ID aplikace:"); draw_text(190, y, "A0001010"); y += 35;
    draw_text(0, y, "Syst\xC9mov\xDD k\xF3\x64:"); draw_text(190, y, "250460288"); y += 60;

    // Čára přes celou šířku
    for(int i=0; i<384; i++) {
        draw_pixel(i, y);
    }
    y += 40;

    // Služba
    draw_text(0, y, "Slu\x9E\x62\x61:"); 
    draw_text_right(right_edge, y, "V\xDD\x62\xCCr hotovosti"); 
    y += 50;

    // Částka (Č=A8, Á=C1)
    draw_text(0, y, "\xA8\xC1stka:"); 
    draw_text_right(right_edge, y, "25 000,00 K\xA8"); 
    y += 55;

    // Zůstatek (Z=5A, ů=D9)
    draw_text(0, y, "Z\xD9statek:"); 
    draw_text_right(right_edge, y, "1 886 366,78 K\xA8"); 
    y += 60;

    // Druhá čára
    for(int i=0; i<384; i++) {
        draw_pixel(i, y);
    }
    y += 50;

    // Patička - vycentrovaná
    draw_text(70, y, "Infolinka: 277 207 207"); y += 60;
    draw_text(100, y, "D\xCCkujeme V\xC1m"); y += 35;
    draw_text(65, y, "za vyu\x9Eit\xCD na\x99ich slu\x9E\x65\x62."); y += 60;

    // Spodní text (ú=\xFA, č=\xE8 - podle tvé tabulky)
    draw_text(0, y, "Se Standard účtem a Plus \xFA\xE8tem"); y += 35;
    draw_text(0, y, "V\xE1\x9A v\xFD\x62\xCCr z na\x99ich 1500 bankomat\xFA"); y += 35;
    draw_text(0, y, "nestoj\xED ani korunu.");
    draw_text(0, y, " ");
    draw_text(0, y, " ");
   draw_text(0, y, " ");
    draw_text(0, y, " ");
   draw_text(0, y, " ");
    draw_text(0, y, " ");

    // ODESLÁNÍ
    int total_size = 2 + (IMG_HEIGHT * PRN_WIDTH_BYTES);
    uint8_t *prnbuf = (uint8_t*)malloc(total_size);
    if(prnbuf) {
        memset(prnbuf, 0, total_size);
        prnbuf[0] = 0x04; 
        prnbuf[1] = 0x00;
        for (int i = 0; i < IMG_HEIGHT; i++) {
            memcpy(&prnbuf[2 + (i * 48)], temp_buffer[i], 48);
        }
        int fd = open(PRINTER_DEVICE, O_WRONLY);
        if (fd >= 0) { 
            write(fd, prnbuf, total_size); 
            fsync(fd); 
            close(fd); 
        }
        free(prnbuf);
    }
    printf("--- HOTOVO ---\n"); fflush(stdout);
}
    
