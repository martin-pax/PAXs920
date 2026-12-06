#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <math.h>

// Definice názvu BMP souboru
#define BMP_FILENAME "breitling24.bmp"

// Struktury pro BMP hlavičky
#pragma pack(push, 1)
typedef struct {
    uint16_t bfType;
    uint32_t bfSize;
    uint16_t bfReserved1;
    uint16_t bfReserved2;
    uint32_t bfOffBits;
} BITMAPFILEHEADER;

typedef struct {
    uint32_t biSize;
    int32_t  biWidth;
    int32_t  biHeight;
    uint16_t biPlanes;
    uint16_t biBitCount;
    uint32_t biCompression;
    uint32_t biSizeImage;
    int32_t  biXPelsPerMeter;
    int32_t  biYPelsPerMeter;
    uint32_t biClrUsed;
    uint32_t biClrImportant;
} BITMAPINFOHEADER;
#pragma pack(pop)

// Funkce pro načtení BMP souboru
uint8_t* loadBMP(const char *filename, BITMAPINFOHEADER *bih) {
    FILE *file = fopen(filename, "rb");
    if (!file) {
        perror("Error opening BMP file");
        return NULL;
    }

    BITMAPFILEHEADER bfh;
    fread(&bfh, sizeof(BITMAPFILEHEADER), 1, file);
    fread(bih, sizeof(BITMAPINFOHEADER), 1, file);

    if (bfh.bfType != 0x4D42) { // Check for 'BM' magic number
        fclose(file);
        printf("Not a valid BMP file: %s\n", filename);
        return NULL;
    }

    fseek(file, bfh.bfOffBits, SEEK_SET);

    uint8_t *data = (uint8_t*)malloc(bih->biSizeImage);
    fread(data, 1, bih->biSizeImage, file);

    fclose(file);
    return data;
}

// Funkce pro konverzi 24bit RGB na RGB565
uint16_t rgb24_to_rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

// Funkce pro kreslení silné čáry na framebuffer
void drawThickLine(uint16_t *buffer, int x0, int y0, int x1, int y1, uint16_t color, int thickness, int screenWidth, int screenHeight) {
    int dx = abs(x1 - x0);
    int dy = abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;

    for (int i = -thickness / 2; i <= thickness / 2; i++) {
        int x = x0;
        int y = y0;
        int e2;

        while (1) {
            for (int j = -thickness / 2; j <= thickness / 2; j++) {
                int nx = x + i * sy + j * sx;
                int ny = y + i * sx + j * sy;
                if (nx >= 0 && nx < screenWidth && ny >= 0 && ny < screenHeight) {
                    buffer[ny * screenWidth + nx] = color;
                }
            }
            if (x == x1 && y == y1) break;
            e2 = 2 * err;
            if (e2 > -dy) { err -= dy; x += sx; }
            if (e2 < dx) { err += dx; y += sy; }
        }
    }
}

// Funkce pro vykreslení hodinových ručiček s posunutím středu
void drawClockHands(uint16_t *buffer, int screenWidth, int screenHeight, struct tm *currentTime, int stredX, int stredY) {
    int cx = screenWidth / 2 + stredX; // Posunutí středu v rovině X
    int cy = screenHeight / 2 + stredY; // Posunutí středu v rovině Y
    int maxHandLength = (screenHeight < screenWidth ? screenHeight : screenWidth) / 2 - 10;

    double pi = M_PI;
    double hourAngle = (currentTime->tm_hour % 12 + currentTime->tm_min / 60.0) * (2 * pi / 12) ;
    double minuteAngle = (currentTime->tm_min + currentTime->tm_sec / 60.0) * (2 * pi / 60) ;
    double secondAngle = currentTime->tm_sec * (2 * pi / 60) ;

    int hourHandLength = maxHandLength * 0.5;
    int minuteHandLength = maxHandLength * 0.75;
    int secondHandLength = maxHandLength * 0.9;

    int hourX = cx + hourHandLength * cos(hourAngle);
    int hourY = cy + hourHandLength * sin(hourAngle);

    int minuteX = cx + minuteHandLength * cos(minuteAngle);
    int minuteY = cy + minuteHandLength * sin(minuteAngle);

    int secondX = cx + secondHandLength * cos(secondAngle);
    int secondY = cy + secondHandLength * sin(secondAngle);

    uint16_t silverColor = 0xC618; // RGB565 for silver color
    uint16_t lightSilverColor = 0xFFFF; // RGB565 for light silver color
    uint16_t redColor = 0xF800; // RGB565 for red color

    // Draw hour hand with light silver on the first half and silver on the second half
    drawThickLine(buffer, cx, cy, cx + hourHandLength / 2 * cos(hourAngle), cy + hourHandLength / 2 * sin(hourAngle), lightSilverColor, 4, screenWidth, screenHeight);
    drawThickLine(buffer, cx, cy, hourX, hourY, silverColor, 4, screenWidth, screenHeight);

    // Draw minute hand with light silver on the first half and silver on the second half
    drawThickLine(buffer, cx, cy, cx + minuteHandLength / 2 * cos(minuteAngle), cy + minuteHandLength / 2 * sin(minuteAngle), lightSilverColor, 4, screenWidth, screenHeight);
    drawThickLine(buffer, cx, cy, minuteX, minuteY, silverColor, 4, screenWidth, screenHeight);

    // Draw second hand in red
    drawThickLine(buffer, cx, cy, secondX, secondY, redColor, 2, screenWidth, screenHeight);
}

// Funkce pro zobrazení obrázku na framebufferu s double bufferingem
void displayImage(const char *bmp_file, uint16_t *buffer1, uint16_t *buffer2, struct fb_var_screeninfo vinfo, long screensize) {
    BITMAPINFOHEADER bih;
    uint8_t *bmp_data = loadBMP(bmp_file, &bih);
    if (!bmp_data) {
        return;
    }

    int width = bih.biWidth;
    int height = bih.biHeight;
    int pad = (4 - (width * 3) % 4) % 4;

    for (int y = 0; y < height && y < vinfo.yres; ++y) {
        for (int x = 0; x < width && x < vinfo.xres; ++x) {
            int bmp_index = (y * (width * 3 + pad)) + (x * 3);
            uint8_t b = bmp_data[bmp_index];
            uint8_t g = bmp_data[bmp_index + 1];
            uint8_t r = bmp_data[bmp_index + 2];

            uint16_t pixel565 = rgb24_to_rgb565(r, g, b);

            int framebuffer_index = ((vinfo.yres - 1 - y) * vinfo.xres) + x;
            buffer1[framebuffer_index] = pixel565;
            buffer2[framebuffer_index] = pixel565;
        }
    }

    free(bmp_data);
}

int _init() {
    int fb_fd = open("/dev/fb", O_RDWR);
    if (fb_fd == -1) {
        perror("Error opening framebuffer device");
        return 1;
    }

    struct fb_var_screeninfo vinfo;
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) == -1) {
        perror("Error reading variable information");
        close(fb_fd);
        return 1;
    }

    long screensize = vinfo.yres_virtual * vinfo.xres_virtual * vinfo.bits_per_pixel / 8;
    uint16_t *fbp = (uint16_t*)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);

    if ((intptr_t)fbp == -1) {
        perror("Error mapping framebuffer device to memory");
        close(fb_fd);
        return 1;
    }

    uint16_t *buffer1 = (uint16_t*)malloc(screensize);
    uint16_t *buffer2 = (uint16_t*)malloc(screensize);
    if (!buffer1 || !buffer2) {
        perror("Error allocating memory for buffers");
        munmap(fbp, screensize);
        close(fb_fd);
        return 1;
    }

    // Načtení a zobrazení BMP obrázku
    displayImage(BMP_FILENAME, buffer1, buffer2, vinfo, screensize);

    int stredX = 3; // Posunutí středu v rovině X
    int stredY = 0; // Posunutí středu v rovině Y
    int vt=0;
    while (vt!=60) {
        time_t now = time(NULL);
        struct tm *currentTime = localtime(&now);

        // Vymazání back bufferu
        memcpy(buffer2, buffer1, screensize);

        // Vykreslení hodinových ručiček do back bufferu
        drawClockHands(buffer2, vinfo.xres, vinfo.yres, currentTime, stredX, stredY);

        // Překopírování back bufferu do framebufferu (double buffering)
        memcpy(fbp, buffer2, screensize);

        // Diagnostický výstup
        printf("Displayed time: %02d:%02d:%02d\n", currentTime->tm_hour, currentTime->tm_min, currentTime->tm_sec);
        fflush(stdout);
        vt++;
        sleep(1);
    }

    free(buffer1);
    free(buffer2);
    munmap(fbp, screensize);
    close(fb_fd);

    return 0;
}

