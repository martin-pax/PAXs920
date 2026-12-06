#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <sys/mman.h>
#include <stdint.h>
#include <time.h>

// Framebuffer informace
#define FB_DEVICE "/dev/fb"

// Rozměry framebufferu 240x320 (RGB565)
#define FB_WIDTH  240
#define FB_HEIGHT 320
#define FB_BPP    2  // 16-bit (RGB565)

// Adresa pro zápis do framebufferu
uint16_t *fbp = NULL;

// Segmentové definice pro zobrazení čísel
const uint16_t segments[11][5] = {
    {0xFFFF, 0x1881, 0x1881, 0x1881, 0xFFFF}, // 0
    {0x0000, 0x0001, 0xFFFF, 0x0001, 0x0000}, // 1
    {0x1818, 0x1811, 0x1811, 0x1811, 0x1FFF}, // 2
    {0x1818, 0x1811, 0x1811, 0x1811, 0xFFFF}, // 3
    {0xFFFF, 0x0010, 0x0010, 0x0010, 0x0010}, // 4
    {0x1FFF, 0x1810, 0x1811, 0x1811, 0x1811}, // 5
    {0xFFFF, 0x1811, 0x1811, 0x1811, 0x1811}, // 6
    {0x0000, 0x0001, 0x0001, 0x0001, 0xFFFF}, // 7
    {0xFFFF, 0x1811, 0x1811, 0x1811, 0xFFFF}, // 8
    {0x1FFF, 0x1811, 0x1811, 0x1811, 0xFFFF}, // 9
    {0x0000, 0x0000, 0x0000, 0x0000, 0x0000}  // Dvojtečka
};

// Funkce pro inicializaci framebufferu
int initFramebuffer() {
    int fbfd = open(FB_DEVICE, O_RDWR);
    if (fbfd == -1) {
        perror("Otevření framebufferu selhalo");
        return -1;
    }

    struct fb_var_screeninfo vinfo;
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo)) {
        perror("Chyba při získávání informací o framebufferu");
        close(fbfd);
        return -1;
    }

    size_t screensize = vinfo.yres_virtual * vinfo.xres_virtual * vinfo.bits_per_pixel / 8;
    fbp = (uint16_t *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if ((intptr_t)fbp == -1) {
        perror("Chyba při mapování framebufferu do paměti");
        close(fbfd);
        return -1;
    }

    printf("Framebuffer inicializován (rozlišení %dx%d, %d bpp)\n", vinfo.xres_virtual, vinfo.yres_virtual, vinfo.bits_per_pixel);

    return 0;
}

// Funkce pro vykreslení jednoho čísla na framebuffer
void drawDigit(int x, int y, int digit) {
    if (fbp == NULL) {
        printf("Framebuffer není inicializován.\n");
        return;
    }

// Vykreslení jednotlivých segmentů čísla (otáčení o 90 stupňů)
for (int col = 0; col < 5; col++) {
    uint16_t segment = segments[digit][col]; // Získání segmentu pro danou číslici a sloupec
    for (int row = 0; row < 16; row++) {
    printf("data row  segment col x y: %02d:%02d: - %02d:%02d:%02d\n", (y + row), ((x + col) ),col, x ,y);
    fflush(stdout);
     /*   if (segment & (1 << row)) {
            // Pokud je bit na řádku 'row' v segmentu nastaven (aktivní segment), vykreslit bílý pixel
            *(fbp + ((x + col) * 320) + (y + row)) = 0xFFFF; // Bílá barva pro aktivní segment
        } else {
            // Pokud je bit na řádku 'row' v segmentu vynulován (neaktivní segment), vykreslit černý pixel
            *(fbp + ((x + col) * 320) + (y + row)) = 0x0000; // Černá barva pro neaktivní segment
        }
   */
    }
}
}

// Funkce pro zobrazení času na 7-segmentovém displeji
void displayTime(int hour, int minute) {
    int hour_tens = hour / 10;
    int hour_units = hour % 10;
    int minute_tens = minute / 10;
    int minute_units = minute % 10;

    // Vykreslení času na framebuffer (otáčení o 90 stupňů)
    drawDigit(50, 50, hour_tens);
    drawDigit(50, 100, hour_units);
    drawDigit(50, 150, 10); // Dvojtečka
    drawDigit(50, 180, minute_tens);
    drawDigit(50, 230, minute_units);

    // Aktualizace framebufferu
    fflush(stdout); // Synchronizace výstupu
    msync(fbp, FB_WIDTH * FB_HEIGHT * FB_BPP, MS_SYNC);
}

int _init() {
    if (initFramebuffer() == -1) {
        return 1;
    }

    // Získání aktuálního času
    time_t now;
    struct tm *currentTime;
    int hour, minute;

    while (1) {
        now = time(NULL);
        currentTime = localtime(&now);
        hour = currentTime->tm_hour;
        minute = currentTime->tm_sec ;//_min;

        // Zobrazení času na 7-segmentovém displeji
        printf("Aktuální čas: %02d:%02d\n", hour, minute);
        displayTime(hour, minute);

        // Počkejte jednu sekundu
        sleep(1);
    }

    munmap(fbp, FB_WIDTH * FB_HEIGHT * FB_BPP);
    return 0;
}

