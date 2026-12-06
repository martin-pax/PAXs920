#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>

#include "logo_color.h" 

#define FB_DEVICE "/dev/fb" // Opraveno dle vašeho systému

void _init(void) {
    int fbfd = open(FB_DEVICE, O_RDWR);
    if (fbfd == -1) {
        printf("Chyba: Nelze otevrit %s\n", FB_DEVICE);
        return;
    }

    struct fb_var_screeninfo vinfo;
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) == -1) {
        printf("Chyba: ioctl failed\n");
        close(fbfd);
        return;
    }

    printf("Displej: %dx%d\n", vinfo.xres, vinfo.yres);

    long int screensize = vinfo.xres * vinfo.yres * vinfo.bits_per_pixel / 8;
    unsigned short *fbp = (unsigned short *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    
    if ((long)fbp == -1) {
        close(fbfd);
        return;
    }

    // --- VÝPOČET STŘEDU PRO OTOČENÉ LOGO ---
    // Po otočení bude šířka obrázku = LOGO_H a výška = LOGO_W
    // Proto při centrování prohazujeme rozměry loga
    
    int rotated_w = LOGO_H;
    int rotated_h = LOGO_W;

    int start_x = (vinfo.xres - rotated_w) / 2;
    int start_y = (vinfo.yres - rotated_h) / 2;

    printf("Kreslim otocene logo na [%d, %d]\n", start_x, start_y);

    // --- VYKRESLOVÁNÍ S ROTACÍ ---
    for (int y = 0; y < LOGO_H; y++) {
        for (int x = 0; x < LOGO_W; x++) {
            
            // Načteme barvu z původního (neotočeného) pole
            unsigned short color = logo_rgb565[y * LOGO_W + x];

            // Transformace souřadnic (Rotace o 90 stupňů doprava)
            // Původní X se stane Y
            // Původní Y se stane inverzním X
            
            // Varianta 1: Rotace 90° doprava (Clockwise)
            int dest_x = start_x + (LOGO_H - 1 - y);
            int dest_y = start_y + x;

            /* 
            // Varianta 2: Pokud by to bylo vzhůru nohama, zkuste Rotaci 270°:
            int dest_x = start_x + y;
            int dest_y = start_y + (LOGO_W - 1 - x);
            */

            // Kontrola bounds
            if (dest_x >= 0 && dest_x < vinfo.xres && dest_y >= 0 && dest_y < vinfo.yres) {
                long int location = dest_x + (dest_y * vinfo.xres);
                fbp[location] = color;
            }
        }
    }

    munmap(fbp, screensize);
    close(fbfd);
    printf("Hotovo.\n");
}
