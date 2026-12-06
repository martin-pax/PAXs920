#ifndef FB_H
#define FB_H

#include <stdint.h>
#include <unistd.h>
#include <string.h>

// PAX S920 Rozlišení a BPP
#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#define BPP           2      // bytes per pixel (RGB565)

typedef uint16_t color_t; // POUZE ZDE DEFINOVÁNO!

color_t *fb_init(int *fd_out);
void fb_close(color_t *fbp, int fd);
void draw_pixel(color_t *buffer, int x, int y, color_t color);
void clear_buffer(color_t *buffer, color_t color);

#endif /* FB_H */
