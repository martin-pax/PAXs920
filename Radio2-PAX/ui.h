#ifndef UI_H
#define UI_H

#include <time.h>
#include <stdint.h>
#include "fb.h"    // Pro color_t a rozměry obrazovky
#include "font.h"  // Pro FONT_WIDTH, FONT_HEIGHT

// Externí deklarace globálních proměnných, které UI potřebuje
extern color_t *g_ui_buffer;
extern color_t *g_fbp; 
extern int g_volume_percent;

// Definice barev pro RGB565
#define COLOR_BLACK 0x0000
#define COLOR_WHITE 0xFFFF
#define COLOR_GREEN 0x07E0
#define COLOR_CYAN  0x07FF

#define STATION_NAME "PLUS Krakow – MIX HITS"

// Funkce pro kreslení a aktualizaci
void zobraz_info(float scale);
// read_battery bude statická v ui.c
static int read_battery(int *percent, char *status, size_t status_sz);

#endif /* UI_H */
