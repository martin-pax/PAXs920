#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <termios.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <ifaddrs.h>
#include <netdb.h>

#include "FreeSans15pt8b.h"

#define PRINTER_DEVICE "/dev/printer"
#define FB_DEVICE "/dev/fb"
#define MAX_X 320
#define MAX_Y 240
#define IMG_HEIGHT 2000 

uint8_t temp_buffer[IMG_HEIGHT][48];
uint16_t *fbp = NULL;
int current_y = 20;
int highest_y = 0;

#define pgm_read_byte(addr) (*(const uint8_t *)(addr))

void my_log(const char *format, ...) {
    va_list args; va_start(args, format);
    vprintf(format, args); va_end(args);
    printf("\n"); fflush(stdout); 
}

void draw_pixel(int x, int y) {
    if (x >= 0 && x < 384 && y >= 0 && y < IMG_HEIGHT) {
        temp_buffer[y][x / 8] |= (0x80 >> (x % 8));
        if (y > highest_y) highest_y = y;
    }
    if (fbp && x >= 0 && x < MAX_X && y >= 0 && y < MAX_Y) {
        fbp[y * MAX_X + x] = 0x07E0;
    }
}

int draw_gfx_char(int x, int y, uint16_t c) {
    GFXfont *gfxFont = (GFXfont *)&FreeSans15pt8b;
    if (c < gfxFont->first || c > gfxFont->last) return 0;
    GFXglyph *glyph = &(((GFXglyph *)gfxFont->glyph)[c - gfxFont->first]);
    uint8_t *bitmap = gfxFont->bitmap;
    uint16_t bo = glyph->bitmapOffset;
    uint8_t w = glyph->width, h = glyph->height;
    int8_t xo = glyph->xOffset, yo = glyph->yOffset;
    uint8_t xx, yy, bits = 0, bit = 0;
    for(yy=0; yy<h; yy++) {
        for (xx=0; xx<w; xx++) {
            if(!(bit++ & 7)) bits = pgm_read_byte(&bitmap[bo++]);
            if(bits & 0x80) draw_pixel(x + xo + xx, y + yo + yy);
            bits <<= 1;
        }
    }
    return glyph->xAdvance;
}

void draw_text(int x, int y, const char *str) {
    int cx = x; const char *p = str;
    while (*p) { cx += draw_gfx_char(cx, y, (uint16_t)((uint8_t)*p)); p++; }
}

void flush_to_printer() {
    if (highest_y == 0) return;
    int h = highest_y + 40; if (h > IMG_HEIGHT) h = IMG_HEIGHT;
    uint8_t *prnbuf = malloc(2 + (h * 48));
    if (!prnbuf) return;
    memset(prnbuf, 0, 2 + (h * 48));
    prnbuf[0] = 0x04; prnbuf[1] = 0x00;
    for (int i = 0; i < h; i++) memcpy(&prnbuf[2 + (i * 48)], temp_buffer[i], 48);
    int fd = open(PRINTER_DEVICE, O_WRONLY);
    if (fd >= 0) { 
        write(fd, prnbuf, 2 + (h * 48)); 
        fsync(fd); 
        close(fd); 
        my_log(">>> Vytisteno %d radek.", h);
    }
    free(prnbuf);
    memset(temp_buffer, 0, sizeof(temp_buffer));
    highest_y = 0; current_y = 20;
}

int read_exact(int sock, uint8_t *buf, int len) {
    int received = 0;
    while (received < len) {
        int n = read(sock, buf + received, len - received);
        if (n <= 0) break;
        received += n;
    }
    return received;
}

void process_data(int sock) {
    uint8_t buf[4096];
    ssize_t n;
    while ((n = read(sock, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++) {
            if (buf[i] == 0x1B) {
                if (i + 1 >= n) break;
                uint8_t cmd = buf[i+1];
                if (cmd == 0x4C) {
                    int cols = buf[i+2] | (buf[i+3] << 8);
                    i += 4;
                    uint8_t *gdata = malloc(cols);
                    int in_buf = n - i;
                    if (in_buf >= cols) { memcpy(gdata, buf + i, cols); i += (cols - 1); }
                    else { memcpy(gdata, buf + i, in_buf); read_exact(sock, gdata + in_buf, cols - in_buf); i = n; }
                    for (int c = 0; c < cols; c++) {
                        for (int b = 0; b < 8; b++) {
                            if (gdata[c] & (0x80 >> b)) draw_pixel(c, current_y + b);
                        }
                    }
                    free(gdata);
                } else if (cmd == 0x4A) {
                    current_y += (buf[i+2] / 3); i += 2;
                }
            } else if (buf[i] == 0x0A) { current_y += 12; }
            if (current_y > IMG_HEIGHT - 50) flush_to_printer();
        }
    }
}

void _init(void) {
    int fbfd = open(FB_DEVICE, O_RDWR);
    if (fbfd >= 0) {
        fbp = (uint16_t *)mmap(0, MAX_X * MAX_Y * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
        if (fbp != (void*)-1) memset(fbp, 0, MAX_X * MAX_Y * 2);
    }

    char ip[64] = "0.0.0.0";
    struct ifaddrs *ifaddr, *ifa;
    if (getifaddrs(&ifaddr) == 0) {
        for (ifa = ifaddr; ifa != NULL; ifa = ifa->ifa_next) {
            if (ifa->ifa_addr && ifa->ifa_addr->sa_family == AF_INET) {
                char h[64]; getnameinfo(ifa->ifa_addr, sizeof(struct sockaddr_in), h, 64, NULL, 0, NI_NUMERICHOST);
                if (strcmp(h, "127.0.0.1") != 0) { strcpy(ip, h); break; }
            }
        }
        freeifaddrs(ifaddr);
    }

    // --- INTRO POUZE NA FRAMEBUFFER ---
    if (fbp && fbp != (void*)-1) {
        draw_text(10, 50, "IBM 9-PIN printer");
        draw_text(10, 80, ip);
        draw_text(10, 110, "port 9100 READY");
    }
    // Vyčistíme buffer tiskárny pro případ, že draw_text něco nakreslil (v draw_pixel se plní oba)
    memset(temp_buffer, 0, sizeof(temp_buffer));
    highest_y = 0; current_y = 20;

    int s_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1; setsockopt(s_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in addr; memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET; addr.sin_addr.s_addr = INADDR_ANY; addr.sin_port = htons(9100);
    bind(s_fd, (struct sockaddr *)&addr, sizeof(addr));
    listen(s_fd, 5);

    my_log("--- SERVER START (IP: %s) ---", ip);

    int k_fd = open("/dev/tty0", O_RDONLY | O_NONBLOCK);
    while (1) {
        char k; if (k_fd >= 0 && read(k_fd, &k, 1) > 0) break;
        fd_set fds; struct timeval tv = {0, 100000};
        FD_ZERO(&fds); FD_SET(s_fd, &fds);
        if (select(s_fd + 1, &fds, NULL, NULL, &tv) > 0) {
            int c_fd = accept(s_fd, NULL, NULL);
            if (c_fd >= 0) {
                // Smažeme FB pro zobrazení reálného tisku z Windows
                if (fbp && fbp != (void*)-1) memset(fbp, 0, MAX_X * MAX_Y * 2);
                process_data(c_fd);
                flush_to_printer();
                close(c_fd);
            }
        }
    }
    close(s_fd);
    if (fbp && fbp != (void*)-1) munmap(fbp, MAX_X * MAX_Y * 2);
}
