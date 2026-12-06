#ifndef VGA_TEXT_H
#define VGA_TEXT_H

#include <stdint.h>

int vga_init();
void vga_shutdown();
void vga_clear(uint16_t color);
void vga_draw_char(int col, int row, char c, uint16_t color);
void vga_draw_text(int col, int row, const char *text, uint16_t color);
uint16_t rgb(uint8_t r, uint8_t g, uint8_t b);

#endif

