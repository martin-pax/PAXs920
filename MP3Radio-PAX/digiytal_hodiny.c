// -----------------------------------------------------------------------------
// PAX S920 – Velké 7-segmentové hodiny na framebufferu (/dev/fb)
// -----------------------------------------------------------------------------
// RGB565, fullscreen 320x480
// Segmentová čísla podle masky (gf edc ba)
// -----------------------------------------------------------------------------

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <time.h>

// -----------------------------------------------------------------------------
// Framebuffer parametry PAX S920
// -----------------------------------------------------------------------------

uint8_t *fbp = NULL;
int fbfd;
int stride = 640;     // 320 * 2 bajty
int fb_width  = 320;
int fb_height = 480;

// -----------------------------------------------------------------------------
// put_pixel()
// -----------------------------------------------------------------------------

void put_pixel(int x, int y, uint16_t color)
{
    if (x < 0 || y < 0 || x >= fb_width || y >= fb_height) return;
    *((uint16_t*)(fbp + y * stride + x * 2)) = color;
}

// -----------------------------------------------------------------------------
// Vyplněný obdélník
// -----------------------------------------------------------------------------

void draw_filled_rect(int x, int y, int w, int h, uint16_t color)
{
    for (int yy = 0; yy < h; yy++) {
        for (int xx = 0; xx < w; xx++) {
            put_pixel(x + xx, y + yy, color);
        }
    }
}

// -----------------------------------------------------------------------------
// 7-segment – rozměry
// -----------------------------------------------------------------------------

int seg_len = 40;
int seg_h   = 8;

int seg_w   = 8;
int seg_vh  = 40;

// -----------------------------------------------------------------------------
// Segment masky (gf edc ba)
// -----------------------------------------------------------------------------

uint8_t segment_masks[10] = {
    0x3F, // 0
    0x06, // 1
    0x5B, // 2
    0x4F, // 3
    0x66, // 4
    0x6D, // 5
    0x7D, // 6
    0x07, // 7
    0x7F, // 8
    0x6F  // 9
};

// -----------------------------------------------------------------------------
// Segmenty – A B C D E F G
// -----------------------------------------------------------------------------

void draw_segment_a(int x, int y, uint16_t c) {
    draw_filled_rect(x + seg_w, y, seg_len, seg_h, c);
}

void draw_segment_b(int x, int y, uint16_t c) {
    draw_filled_rect(x + seg_w + seg_len, y + seg_h, seg_w, seg_vh, c);
}

void draw_segment_c(int x, int y, uint16_t c) {
    draw_filled_rect(x + seg_w + seg_len, y + seg_h*2 + seg_vh, seg_w, seg_vh, c);
}

void draw_segment_d(int x, int y, uint16_t c) {
    draw_filled_rect(x + seg_w, y + seg_h*3 + seg_vh*2, seg_len, seg_h, c);
}

void draw_segment_e(int x, int y, uint16_t c) {
    draw_filled_rect(x, y + seg_h*2 + seg_vh, seg_w, seg_vh, c);
}

void draw_segment_f(int x, int y, uint16_t c) {
    draw_filled_rect(x, y + seg_h, seg_w, seg_vh, c);
}

void draw_segment_g(int x, int y, uint16_t c) {
    draw_filled_rect(x + seg_w, y + seg_h*2 + seg_vh, seg_len, seg_h, c);
}

// -----------------------------------------------------------------------------
// 7-segment číslice
// -----------------------------------------------------------------------------

void draw_7seg_digit(int digit, int x, int y, uint16_t color)
{
    uint8_t m = segment_masks[digit];

    if (m & (1 << 0)) draw_segment_a(x, y, color);
    if (m & (1 << 1)) draw_segment_b(x, y, color);
    if (m & (1 << 2)) draw_segment_c(x, y, color);
    if (m & (1 << 3)) draw_segment_d(x, y, color);
    if (m & (1 << 4)) draw_segment_e(x, y, color);
    if (m & (1 << 5)) draw_segment_f(x, y, color);
    if (m & (1 << 6)) draw_segment_g(x, y, color);
}

// -----------------------------------------------------------------------------
// Čištění obrazovky
// -----------------------------------------------------------------------------

void clear_screen(uint16_t col)
{
    for (int y = 0; y < fb_height; y++) {
        for (int x = 0; x < fb_width; x++) {
            put_pixel(x, y, col);
        }
    }
}

// -----------------------------------------------------------------------------
// MAIN (_init)
// -----------------------------------------------------------------------------

void _init()
{
    fbfd = open("/dev/fb", O_RDWR);
    if (fbfd < 0) {
        printf("Nelze otevrit /dev/fb\n");
        return;
    }

    fbp = mmap(0, fb_width * fb_height * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);

    if (fbp == MAP_FAILED) {
        printf("mmap selhalo\n");
        return;
    }

    clear_screen(0x0000); // černá

    while (1) {

        time_t t = time(NULL);
        struct tm *tm = localtime(&t);

        int H = tm->tm_hour;
        int M = tm->tm_min;

        clear_screen(0x0000);

        // bílá
        uint16_t col = 0xFFFF;

        // pozice
        int start_x = 20;
        int start_y = 60;

        // HH:MM
        draw_7seg_digit(H / 10, start_x,          start_y, col);
        draw_7seg_digit(H % 10, start_x + 90,     start_y, col);

        draw_filled_rect(start_x + 180, start_y + 40, 8, 8, col);     // dvojtečka
        draw_filled_rect(start_x + 180, start_y + 80, 8, 8, col);

        draw_7seg_digit(M / 10, start_x + 200,    start_y, col);
        draw_7seg_digit(M % 10, start_x + 290,    start_y, col);

        usleep(200000);
    }
}

