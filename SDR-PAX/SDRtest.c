#include <stdio.h>
#include <sys/mman.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <linux/input.h>

#include "fontCZ.h"

#define FB_DEV "/dev/fb"
#define COLOR_YAESU_BG    0xFB00  
#define COLOR_BLACK       0x0000
#define COLOR_RED         0xF800
#define COLOR_GREY        0x4208

static int fbfd = -1;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static unsigned short *fb_ptr = NULL;
static unsigned short *back_buffer = NULL;

// --- OPRAVENÁ ROTACE (otočeno o 180° oproti minulé verzi) ---
void fast_pixel_rot(unsigned short *dst, int x, int y, uint16_t color) {
    // Převracíme X i Y souřadnice pro otočení obrazu
    int nx = 319 - y; 
    int ny = x;
    if (nx >= 0 && nx < 320 && ny >= 0 && ny < 240) {
        dst[ny * 320 + nx] = color;
    }
}

// --- SEGMENTY SE ŠIKMÝMI KONCI (Zeštíhlené) ---

void draw_h_seg(unsigned short *dst, int x, int y, int l, int t, uint16_t color) {
    for (int j = 0; j < t; j++) {
        int trim = (j < t/2) ? (t/2 - j) : (j - (t - 1 - t/2));
        if (trim < 0) trim = 0;
        for (int i = trim; i < l - trim; i++) {
            fast_pixel_rot(dst, x + i, y + j, color);
        }
    }
}

void draw_v_seg(unsigned short *dst, int x, int y, int l, int t, uint16_t color) {
    for (int i = 0; i < t; i++) {
        int trim = (i < t/2) ? (t/2 - i) : (i - (t - 1 - t/2));
        if (trim < 0) trim = 0;
        for (int j = trim; j < l - trim; j++) {
            fast_pixel_rot(dst, x + i, y + j, color);
        }
    }
}

void draw_7seg_pro(unsigned short *dst, int x, int y, char digit, int scale, uint16_t color) {
    int t = 2 * scale + 1; // Zeštíhleno
    int l = 12 * scale; 
    unsigned char s = 0;

    switch (digit) {
        case '0': s = 0x3F; break; case '1': s = 0x06; break;
        case '2': s = 0x5B; break; case '3': s = 0x4F; break;
        case '4': s = 0x66; break; case '5': s = 0x6D; break;
        case '6': s = 0x7D; break; case '7': s = 0x07; break;
        case '8': s = 0x7F; break; case '9': s = 0x6F; break;
        case '.': 
            for(int i=0; i<t; i++) for(int j=0; j<t; j++) fast_pixel_rot(dst, x+l/2+i, y+2*l+j, color); 
            return;
    }

    if (s & 0x01) draw_h_seg(dst, x, y, l, t, color);                       // a
    if (s & 0x02) draw_v_seg(dst, x + l - t, y, l, t, color);              // b
    if (s & 0x04) draw_v_seg(dst, x + l - t, y + l, l, t, color);          // c
    if (s & 0x08) draw_h_seg(dst, x, y + 2*l - t, l, t, color);            // d
    if (s & 0x10) draw_v_seg(dst, x, y + l, l, t, color);                  // e
    if (s & 0x20) draw_v_seg(dst, x, y, l, t, color);                      // f
    if (s & 0x40) draw_h_seg(dst, x, y + l - t/2, l, t, color);            // g
}

void draw_freq_pro(unsigned short *dst, int x, int y, const char* freq, int scale, uint16_t color) {
    while (*freq) {
        if (*freq == '.') {
            draw_7seg_pro(dst, x - 4*scale, y, '.', scale, color);
            x += 6 * scale;
        } else {
            draw_7seg_pro(dst, x, y, *freq, scale, color);
            x += 16 * scale;
        }
        freq++;
    }
}

int check_exit() {
    static int fds[4] = {-2, -2, -2, -2};
    if (fds[0] == -2) {
        for(int i=0; i<4; i++) {
            char path[24]; sprintf(path, "/dev/input/event%d", i);
            fds[i] = open(path, O_RDONLY | O_NONBLOCK);
        }
    }
    struct input_event ev;
    for (int i = 0; i < 4; i++) {
        if (fds[i] < 0) continue;
        if (read(fds[i], &ev, sizeof(ev)) == sizeof(ev)) {
            if (ev.type == EV_KEY && ev.value == 1) return 1;
        }
    }
    return 0;
}

void _init(void) {
    fbfd = open(FB_DEV, O_RDWR);
    if (fbfd < 0) return;
    ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo);
    ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo);
    fb_ptr = mmap(0, finfo.line_length * vinfo.yres, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    back_buffer = malloc(320 * 240 * 2);

    while (!check_exit()) {
        for (int i = 0; i < 320 * 240; i++) back_buffer[i] = COLOR_YAESU_BG;

        // Všechny texty posunuty tak, aby odpovídaly nové orientaci
        draw_text_rot270(back_buffer, "MAIN      40m      03:32 UTC", 305, 15, COLOR_BLACK, 1);
        draw_freq_pro(back_buffer, 70, 40, "7.099.900", 2, COLOR_BLACK);

        draw_text_rot270(back_buffer, "SUB   FT-991   LSB RCV", 150, 15, COLOR_BLACK, 1);
        draw_freq_pro(back_buffer, 175, 60, "7.060.000", 1, COLOR_GREY);

        draw_text_rot270(back_buffer, "S 1 3 5 7 9 +10 +30 +60", 220, 20, COLOR_BLACK, 1);
        for(int i=0; i<20; i++) {
            uint16_t c = (i > 14) ? COLOR_RED : COLOR_BLACK;
            for(int h=0; h<5; h++) {
                int trim = (h < 2) ? (2 - h) : (h - 2);
                for(int w=trim; w<10-trim; w++) fast_pixel_rot(back_buffer, 230+h, 20 + i*10 + w, c);
            }
        }

        draw_text_rot270(back_buffer, "[ KEYPAD ]          [ MENU ]", 25, 20, COLOR_BLACK, 1);

        memcpy(fb_ptr, back_buffer, 320 * 240 * 2);
        usleep(100000); 
    }

    memset(fb_ptr, 0, 320 * 240 * 2);
    free(back_buffer);
    munmap(fb_ptr, finfo.line_length * vinfo.yres);
    close(fbfd);
}
