#include "fb.h"
#include <stdio.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <errno.h>

#define FB_PATH "/dev/fb"

color_t *fb_init(int *out_fd)
{
    int fb_fd = open(FB_PATH, O_RDWR);
    if (fb_fd < 0) {
        perror("[FB] open fb");
        return NULL;
    }
    
    struct fb_var_screeninfo vinfo;
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        perror("[FB] FBIOGET_VSCREENINFO");
        close(fb_fd);
        return NULL;
    }

    size_t fb_size = SCREEN_WIDTH * SCREEN_HEIGHT * BPP;
    color_t *fbp = (color_t*)mmap(0, fb_size,
                                   PROT_READ | PROT_WRITE,
                                   MAP_SHARED, fb_fd, 0);
    if (fbp == MAP_FAILED) {
        perror("[FB] mmap fb");
        close(fb_fd);
        return NULL;
    }
    
    if (out_fd) *out_fd = fb_fd;
    printf("[FB] Framebuffer inicializován (320x240 RGB565).\n");
    return fbp;
}

void fb_close(color_t *fbp, int fb_fd)
{
    if (fbp)
        munmap(fbp, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
    if (fb_fd >= 0)
        close(fb_fd);
    printf("[FB] Framebuffer uvolněn.\n");
}

// Stejné "nastojato" mapování jako v tvém původním kódu
void draw_pixel(color_t *buffer, int x, int y, color_t color)
{
    if (y >= 0 && y < SCREEN_WIDTH && x >= 0 && x < SCREEN_HEIGHT) {
        buffer[(SCREEN_WIDTH * SCREEN_HEIGHT) -
               ((SCREEN_HEIGHT - x) * SCREEN_WIDTH + y)] = color;
    }
}

void clear_buffer(color_t *buffer, color_t color)
{
    int pixels = SCREEN_WIDTH * SCREEN_HEIGHT;
    for (int i = 0; i < pixels; i++)
        buffer[i] = color;
}
