#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <unistd.h>
#include <string.h>

#define FB_DEVICE "/dev/fb"
#define WIDTH 320
#define HEIGHT 240

static uint16_t rgb24_to_rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

static void draw_char(uint16_t *fb, int x, int y, char c, uint16_t color) {
    static const uint8_t font[96][8] = {
        [33 - 32] = {0x00,0x10,0x10,0x10,0x10,0x00,0x10,0x00}, // !
        [72 - 32] = {0x44,0x44,0x7C,0x44,0x44,0x44,0x44,0x00}, // H
        [69 - 32] = {0x7C,0x40,0x78,0x40,0x40,0x7C,0x00,0x00}, // E
        [76 - 32] = {0x40,0x40,0x40,0x40,0x40,0x7C,0x00,0x00}, // L
        [79 - 32] = {0x38,0x44,0x44,0x44,0x44,0x38,0x00,0x00}, // O
        [86 - 32] = {0x44,0x44,0x44,0x7C,0x44,0x44,0x44,0x00}, // V
        [71 - 32] = {0x38,0x44,0x40,0x40,0x44,0x38,0x00,0x00}, // G
        [65 - 32] = {0x10,0x28,0x44,0x7C,0x44,0x44,0x44,0x00}, // A
    };

    if (c < 32 || c > 127) return;
    const uint8_t *bitmap = font[c - 32];
    for (int row = 0; row < 8; ++row) {
        for (int col = 0; col < 8; ++col) {
            if (bitmap[row] & (1 << (7 - col))) {
                int px = x + col;
                int py = y + row;
                if (px >= 0 && px < WIDTH && py >= 0 && py < HEIGHT)
                    fb[py * WIDTH + px] = color;
            }
        }
    }
}

void _init(void) {
    printf("[INFO] === VGA framebuffer test ===\n");

    int fb_fd = open(FB_DEVICE, O_RDWR);
    if (fb_fd < 0) {
        perror("[ERR] open framebuffer");
        return;
    }
    printf("[INFO] Framebuffer device opened: %s\n", FB_DEVICE);

    struct fb_var_screeninfo vinfo;
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo)) {
        perror("[ERR] ioctl FBIOGET_VSCREENINFO");
        close(fb_fd);
        return;
    }
    printf("[INFO] Detected mode: %ux%u %ubpp\n", vinfo.xres, vinfo.yres, vinfo.bits_per_pixel);

    long screensize = vinfo.xres * vinfo.yres * vinfo.bits_per_pixel / 8;
    uint16_t *fbp = (uint16_t *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fbp == MAP_FAILED) {
        perror("[ERR] mmap framebuffer");
        close(fb_fd);
        return;
    }
    printf("[INFO] Framebuffer mapped to memory (%ld bytes)\n", screensize);

    printf("[INFO] Drawing gradient background...\n");
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            uint8_t r = (x * 255) / WIDTH;
            uint8_t g = (y * 255) / HEIGHT;
            uint8_t b = 128;
            fbp[y * WIDTH + x] = rgb24_to_rgb565(r, g, b);
        }
    }

    printf("[INFO] Drawing text...\n");
    draw_char(fbp,  50, 100, 'H', rgb24_to_rgb565(255,255,255));
    draw_char(fbp,  60, 100, 'E', rgb24_to_rgb565(255,255,255));
    draw_char(fbp,  70, 100, 'L', rgb24_to_rgb565(255,255,255));
    draw_char(fbp,  80, 100, 'L', rgb24_to_rgb565(255,255,255));
    draw_char(fbp,  90, 100, 'O', rgb24_to_rgb565(255,255,255));
    draw_char(fbp, 110, 100, 'V', rgb24_to_rgb565(255,255,255));
    draw_char(fbp, 120, 100, 'G', rgb24_to_rgb565(255,255,255));
    draw_char(fbp, 130, 100, 'A', rgb24_to_rgb565(255,255,255));

    printf("[INFO] Text drawn successfully.\n");
    printf("[INFO] Holding screen for 10 seconds...\n");
    sleep(10);

    printf("[INFO] Clearing screen...\n");
    memset(fbp, 0, screensize);

    munmap(fbp, screensize);
    close(fb_fd);
    printf("[INFO] Framebuffer unmapped and closed.\n");
    printf("[INFO] === VGA framebuffer test complete ===\n");
}

