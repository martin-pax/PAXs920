#include "ui.h"
#include "fb.h"
#include "font.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

// IMPLEMENTACE read_battery z tvého původního kódu
static int read_battery(int *percent, char *status, size_t status_sz)
{
    if (percent) *percent = -1;
    if (status && status_sz) status[0] = 0;

    FILE *f = fopen("/sys/class/power_supply/battery/capacity", "r");
    if (f) {
        char line[64];
        if (fgets(line, sizeof(line), f)) {
            if (percent) *percent = atoi(line);
        }
        fclose(f);
    }

    f = fopen("/sys/class/power_supply/battery/status", "r");
    if (f && status && status_sz > 1) {
        if (fgets(status, status_sz, f)) {
            size_t l = strlen(status);
            if (l && (status[l-1] == '\n' || status[l-1] == '\r'))
                status[l-1] = 0;
        }
        fclose(f);
    }
    return 0;
}

// POMOCNÉ FUNKCE
static void draw_char(color_t *buffer, int x, int y, char c, color_t color)
{
    unsigned char uc = (unsigned char)c;
    if (uc == 0 || uc >= FONT_CHAR_COUNT) return; 
    
    // Používáme externí tabulku z font.c
    const uint8_t *glyph = font8x8_basic[uc - 1]; 

    for (int row = 0; row < FONT_HEIGHT; row++) {
        for (int col = 0; col < FONT_WIDTH; col++) {
            if ((glyph[col] >> row) & 1) {
                // draw_pixel je externí z fb.c
                draw_pixel(buffer, x + row, y + col, color);
            }
        }
    }
}

static void draw_text(color_t *buffer, int x, int y,
                      const char *text, color_t color)
{
    while (*text) {
        draw_char(buffer, x, y, *text, color);
        x += FONT_WIDTH; 
        text++;
    }
}

// IMPLEMENTACE UI UPDATE (zobraz_info)
void zobraz_info(float scale)
{
    if (!g_fbp || !g_ui_buffer) return;

    clear_buffer(g_ui_buffer, COLOR_BLACK);

    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    if (!t) {
        struct tm dummy;
        memset(&dummy, 0, sizeof(dummy));
        t = &dummy;
    }

    char line[128];
    int len;
    int x;
    
    // horní řádek – HH:MM 
    snprintf(line, sizeof(line), "%02d:%02d", t->tm_hour, t->tm_min);
    len = (int)strlen(line);
    x = (SCREEN_WIDTH - len * FONT_WIDTH) / 2; 
    if (x < 0) x = 0;
    draw_text(g_ui_buffer, x, 10, line, COLOR_WHITE);

    // střed – název stanice
    snprintf(line, sizeof(line), "%s", STATION_NAME);
    len = (int)strlen(line);
    x = (SCREEN_WIDTH - len * FONT_WIDTH) / 2;
    if (x < 0) x = 0;
    draw_text(g_ui_buffer, x, SCREEN_HEIGHT/2 - 4, line, COLOR_GREEN);

    // baterka + hlasitost dole
    int batt = -1;
    char stat[64];
    read_battery(&batt, stat, sizeof(stat));

    if (batt >= 0) {
        snprintf(line, sizeof(line), "BAT %02d%% %s", batt,
                 (stat[0] ? stat : ""));
    } else {
        snprintf(line, sizeof(line), "BAT --");
    }
    draw_text(g_ui_buffer, 8, SCREEN_HEIGHT - 18, line, COLOR_WHITE);

    // Globální g_volume_percent
    snprintf(line, sizeof(line), "VOL %3d%%", g_volume_percent);
    draw_text(g_ui_buffer, SCREEN_WIDTH - 8 - (int)strlen(line)*FONT_WIDTH,
              SCREEN_HEIGHT - 18, line, COLOR_CYAN);

    // přepis do framebufferu
    memcpy(g_fbp, g_ui_buffer, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
}
