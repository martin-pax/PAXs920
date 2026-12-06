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
#define LISTEN_PORT 9100

uint8_t temp_buffer[IMG_HEIGHT][48];
uint16_t *fbp = NULL;
int current_y = 40;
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

// Čtení ze socketu do úplného naplnění (pro velké grafické bloky)
int read_exact(int sock, uint8_t *buf, int len) {
    int received = 0;
    while (received < len) {
        int n = read(sock, buf + received, len - received);
        if (n <= 0) break;
        received += n;
    }
    return received;
}

void flush_to_printer() {
    if (highest_y == 0) {
        my_log(">>> TISK ZRUSEN: Buffer je prazdny.");
        return;
    }
    int h = (highest_y + 60 > IMG_HEIGHT) ? IMG_HEIGHT : highest_y + 60;
    my_log(">>> TISKNU %d radek...", h);
    
    int total_size = 2 + (h * 48);
    uint8_t *prnbuf = malloc(total_size);
    if (!prnbuf) return;
    
    memset(prnbuf, 0, total_size);
    prnbuf[0] = 0x04; prnbuf[1] = 0x00;
    for (int i = 0; i < h; i++) memcpy(&prnbuf[2 + (i * 48)], temp_buffer[i], 48);
    
    int fd = open(PRINTER_DEVICE, O_WRONLY);
    if (fd >= 0) {
        write(fd, prnbuf, total_size);
        fsync(fd);
        close(fd);
    }
    free(prnbuf);
    // Reset po tisku
    memset(temp_buffer, 0, sizeof(temp_buffer));
    highest_y = 0; current_y = 40;
}

void process_data(int sock) {
    uint8_t buf[8192];
    ssize_t n;
    
    while ((n = read(sock, buf, sizeof(buf))) > 0) {
        my_log("\n>>> PRIJATO %d BYTU", (int)n);
        
        for (int i = 0; i < n; i++) {
            printf("%02X ", buf[i]); fflush(stdout);
            
            if (buf[i] == 0x1B) { // ESC
                if (i + 1 >= n) break;
                uint8_t cmd = buf[i+1];
                
                if (cmd == 0x4C) { // ESC L (Grafika)
                    int cols = buf[i+2] | (buf[i+3] << 8);
                    i += 3;
                    uint8_t *gdata = malloc(cols);
                    int in_buf = n - (i + 1);
                    
                    if (in_buf >= cols) {
                        memcpy(gdata, buf + i + 1, cols);
                        i += cols;
                    } else {
                        memcpy(gdata, buf + i + 1, in_buf);
                        read_exact(sock, gdata + in_buf, cols - in_buf);
                        i = n; 
                    }

                    for (int c = 0; c < cols; c++) {
                        for (int b = 0; b < 8; b++) {
                            if (gdata[c] & (0x80 >> b)) draw_pixel(c, current_y + b);
                        }
                    }
                    printf("[GRAPH %d]", cols); fflush(stdout);
                    free(gdata);
                } 
                else if (cmd == 0x4A) { // ESC J
                    int dist = buf[i+2];
                    current_y += (dist / 3); 
                    printf("[J %d]", dist); fflush(stdout);
                    i += 2;
                }
            } else if (buf[i] == 0x0A) { 
                current_y += 12;
                printf("[LF]"); fflush(stdout);
            } else if (buf[i] == 0x0D) {
                printf("[CR]"); fflush(stdout);
            }
        }
    }
}

void _init(void) {
    // 1. FB PREVIEW
    int fbfd = open(FB_DEVICE, O_RDWR);
    if (fbfd >= 0) {
        fbp = (uint16_t *)mmap(0, MAX_X * MAX_Y * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
        if (fbp != (void*)-1) memset(fbp, 0, MAX_X * MAX_Y * 2);
    }

    // 2. SERVER
    int s_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1; setsockopt(s_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in addr; memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET; addr.sin_addr.s_addr = INADDR_ANY; addr.sin_port = htons(LISTEN_PORT);
    bind(s_fd, (struct sockaddr *)&addr, sizeof(addr));
    listen(s_fd, 5);

    // 3. KLAVESNICE
    int k_fd = open("/dev/tty0", O_RDONLY | O_NONBLOCK);
    my_log("--- IBM 9-PIN SERVER READY ---");

    while (1) {
        char k; if (k_fd >= 0 && read(k_fd, &k, 1) > 0) break;

        fd_set fds; struct timeval tv = {0, 100000};
        FD_ZERO(&fds); FD_SET(s_fd, &fds);
        if (select(s_fd + 1, &fds, NULL, NULL, &tv) > 0) {
            int c_fd = accept(s_fd, NULL, NULL);
            if (c_fd >= 0) {
                // Smazat FB pro novou stranku
                if (fbp && fbp != (void*)-1) memset(fbp, 0, MAX_X * MAX_Y * 2);
                process_data(c_fd);
                flush_to_printer();
                close(c_fd);
            }
        }
    }
    close(s_fd);
}
