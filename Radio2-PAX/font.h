#ifndef FONT_H
#define FONT_H

#include <stdint.h>
#define FONT_CHAR_COUNT 128
#define FONT_WIDTH 8
#define FONT_HEIGHT 8

// Deklarace externí tabulky fontu
extern const uint8_t font8x8_basic[FONT_CHAR_COUNT][FONT_HEIGHT];

#endif /* FONT_H */
