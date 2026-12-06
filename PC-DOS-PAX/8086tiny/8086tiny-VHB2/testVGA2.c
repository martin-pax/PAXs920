#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <sys/mman.h>
#include <errno.h>

#define VGA_WIDTH   320
#define VGA_HEIGHT  240
#define VGA_BPP     16
#define RAM_SIZE    (1024 * 1024)

void _init(void)
{
    printf("[INFO] === VGA framebuffer direct init ===\n");
    fflush(stdout);

    // 1️⃣ otevřeme framebuffer
    int fb_fd = open("/dev/fb", O_RDWR);
    if (fb_fd < 0) {
        perror("[ERR] open /dev/fb");
        return;
    }

    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;

    if (ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo)) {
        perror("[ERR] ioctl FSCREENINFO");
        close(fb_fd);
        return;
    }
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo)) {
        perror("[ERR] ioctl VSCREENINFO");
        close(fb_fd);
        return;
    }

    size_t screensize = vinfo.yres_virtual * finfo.line_length;
    uint8_t *fbp = mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fbp == MAP_FAILED) {
        perror("[ERR] mmap framebuffer");
        close(fb_fd);
        return;
    }

    printf("[DBG] Framebuffer mapped at %p, %ux%u, %ubpp, size=%zu bytes\n",
           fbp, vinfo.xres, vinfo.yres, vinfo.bits_per_pixel, screensize);
           fflush(stdout);

    // 2️⃣ alokujeme RAM (pro simulaci)
    uint8_t *ram = malloc(RAM_SIZE);
    if (!ram) {
        fprintf(stderr, "[ERR] malloc RAM\n");
        munmap(fbp, screensize);
        close(fb_fd);
        return;
    }
    memset(ram, 0, RAM_SIZE);
    printf("[DBG] RAM allocated: %d KB\n", RAM_SIZE / 1024);

    // 3️⃣ naplníme framebuffer testovacím vzorem
    printf("[INFO] Drawing test pattern...\n");
    uint16_t *pix = (uint16_t*)fbp;
    for (int y = 0; y < VGA_HEIGHT; y++) {
        for (int x = 0; x < VGA_WIDTH; x++) {
            uint8_t r = (x * 255) / VGA_WIDTH;
            uint8_t g = (y * 255) / VGA_HEIGHT;
            uint8_t b = ((x ^ y) & 0xFF);
            uint16_t color = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
            pix[y * VGA_WIDTH + x] = color;
        }
    }

    printf("[INFO] Test pattern written to VGA framebuffer.\n");

    // 4️⃣ podržíme obraz
    sleep(5);

    // 5️⃣ vyčistíme
    memset(fbp, 0, screensize);
    munmap(fbp, screensize);
    close(fb_fd);
    free(ram);

    printf("[INFO] VGA framebuffer closed.\n");
    printf("[INFO] === VGA framebuffer direct init complete ===\n");
    fflush(stdout);
}

