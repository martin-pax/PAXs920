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

#define BMP_FILENAME1 "QR320x240.bmp" //tygr.bmp"   //
#define BMP_FILENAME2 "tygr2.bmp"
#define BMP_FILENAME3 "gumacik.bmp"
#define BMP_FILENAME4 "sindikat.bmp"
#define BMP_FILENAME5 "karty.bmp"

#define DISPLAY_TIME 2 // Time to display each image in seconds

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

uint8_t* loadBMP(const char *filename, BITMAPINFOHEADER *bih) {
    FILE *file = fopen(filename, "rb");
    if (!file) {
        perror("Error opening BMP file");
        return NULL;
    }

    BITMAPFILEHEADER bfh;
    fread(&bfh, sizeof(BITMAPFILEHEADER), 1, file);
    fread(bih, sizeof(BITMAPINFOHEADER), 1, file);

    if (bfh.bfType != 0x4D42) {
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

uint16_t rgb24_to_rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

void displayImage(const char *bmp_file, uint16_t *fbp, struct fb_var_screeninfo vinfo, long screensize) {
    BITMAPINFOHEADER bih;
    uint8_t *bmp_data = loadBMP(bmp_file, &bih);
    if (!bmp_data) {
        return;
    }

    int width = bih.biWidth;
    int height = bih.biHeight;
    int pad = (4 - (width * 3) % 4) % 4;

    memset(fbp, 0, screensize); // Clear the framebuffer before displaying the next image

    for (int y = 0; y < height && y < vinfo.yres; ++y) {
        for (int x = 0; x < width && x < vinfo.xres; ++x) {
            int bmp_index = (y * (width * 3 + pad)) + (x * 3);
            uint8_t b = bmp_data[bmp_index];
            uint8_t g = bmp_data[bmp_index + 1];
            uint8_t r = bmp_data[bmp_index + 2];

            uint16_t pixel565 = rgb24_to_rgb565(r, g, b);

            int framebuffer_index = ((vinfo.yres - 1 - y) * vinfo.xres) + x;
            fbp[framebuffer_index] = pixel565;
        }
    }

    free(bmp_data);
}

int _init() {
    const char *bmp_files[] = {BMP_FILENAME1, BMP_FILENAME2, BMP_FILENAME3, BMP_FILENAME4, BMP_FILENAME5};
    int num_files = sizeof(bmp_files) / sizeof(bmp_files[0]);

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
    if ((int)fbp == -1) {
        perror("Error mapping framebuffer device to memory");
        close(fb_fd);
        return 1;
    }

    for (int i = 0; i < num_files; ++i) {
       // i = 0;   // Andz QR
        displayImage(bmp_files[i], fbp, vinfo, screensize);
        sleep(DISPLAY_TIME);
    }

    munmap(fbp, screensize);
    close(fb_fd);

    return 0;
}

