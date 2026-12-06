
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/mman.h>

#include <stdint.h>
#include <sys/ioctl.h>

#define SCREEN_WIDTH 320
#define SCREEN_HEIGHT 240
#define PIXEL_SIZE 2  // 16-bit color (RGB565)

typedef struct {
    int x, y, size;
    uint16_t color;
} Cube;

// Funkce pro vymazání obsahu framebufferu
void clear_framebuffer(uint8_t *buffer, int size) {
    for (int i = 0; i < size; i++) {
        buffer[i] = 0;  // Nastavení každého prvku bufferu na hodnotu 0 (nebo jinou podle potřeby)
    }
} 

void put_pixel(uint16_t *buffer, int x, int y, uint16_t color) {
    int location = x + y * SCREEN_WIDTH;
    buffer[location] = color;
}

void draw_filled_rect(uint16_t *buffer, int x, int y, int w, int h, uint16_t color) {
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) {
            put_pixel(buffer, i, j, color);
        }
    }
}


void draw_line(uint16_t *buffer, int x1, int y1, int x2, int y2, uint16_t color) {
    int dx = abs(x2 - x1);
    int dy = abs(y2 - y1);
    int sx = x1 < x2 ? 1 : -1;
    int sy = y1 < y2 ? 1 : -1;
    int err = (dx > dy ? dx : -dy) / 2;
    int e2;

    while (1) {
        put_pixel(buffer, x1, y1, color);
        if (x1 == x2 && y1 == y2) break;
        e2 = err;
        if (e2 > -dx) { err -= dy; x1 += sx; }
        if (e2 < dy) { err += dx; y1 += sy; }
    }
}


void draw_cube(uint16_t *buffer, int x, int y, int size, uint16_t color) {
    // Top face (filled rectangle)
    draw_filled_rect(buffer, x, y, size, size, color);

    // Left face (outline)
    draw_filled_rect(buffer, x - size / 2, y + size, size, size, color);

    // Right face (outline)
    draw_filled_rect(buffer, x + size / 2, y + size, size, size, color);

    // Front face (lines connecting top face with left and right faces)
    for (int i = 0; i < size; i++) {
        put_pixel(buffer, x, y + i, color); // Vertical line
        put_pixel(buffer, x - size / 2 + i, y + size, color); // Bottom-left diagonal line
        put_pixel(buffer, x + size / 2 - i, y + size, color); // Bottom-right diagonal line
    }
}

int _init() {
    int fbfd = open("/dev/fb", O_RDWR);
    if (fbfd == -1) {
        perror("Error opening framebuffer device");
        return 1;
    }

    struct fb_var_screeninfo vinfo;
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo)) {
        perror("Error reading variable information");
        close(fbfd);
        return 1;
    }

    size_t screensize = vinfo.yres_virtual * vinfo.xres_virtual * PIXEL_SIZE;
   

    uint16_t *framebuffer = (uint16_t *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (framebuffer == MAP_FAILED) {
        perror("Error mapping framebuffer");
        close(fbfd);
        return 1;
    }
     // vymazání obsahu framebufferu
    clear_framebuffer(framebuffer, screensize) ;


 // Draw random lines on the framebuffer
   srand(time(NULL));  // Inicializace generátoru náhodných čísel
    int num_lines = 10;  // Number of random lines to draw

    for (int i = 0; i < num_lines; i++) {
        // Generate random coordinates for the line
        int x1 = rand() % SCREEN_WIDTH;
        int y1 = rand() % SCREEN_HEIGHT;
        int x2 = rand() % SCREEN_WIDTH;
        int y2 = rand() % SCREEN_HEIGHT;

        // Generate random color (RGB565 format)
        uint16_t color = rand() % 0xFFFF;

        // Draw the random line
        draw_line(framebuffer, x1, y1, x2, y2, color);
    }


    // Unmap framebuffer
    munmap(framebuffer, screensize);
    close(fbfd);

    return 0;
}

