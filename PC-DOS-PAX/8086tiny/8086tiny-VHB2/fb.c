#include <stdint.h>
#include <string.h>

#define WIDTH 320
#define HEIGHT 240

static uint16_t framebuffer[WIDTH*HEIGHT]; // RGB565

void put_pixel(int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    if(x<0 || x>=WIDTH || y<0 || y>=HEIGHT) return;
    framebuffer[y*WIDTH + x] = ((r & 0xF8)<<8) | ((g & 0xFC)<<3) | (b>>3);
}

void clear_fb(uint16_t color) {
    for(int i=0;i<WIDTH*HEIGHT;i++) framebuffer[i]=color;
}

uint16_t* get_framebuffer() {
    return framebuffer;
}

