#include <stdio.h>
#include <stdlib.h>
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/mman.h>

#define FB_DEVICE "/dev/fb0"
#define WIDTH 152
#define HEIGHT 152
#define BYTES_PER_PIXEL 2  // RGB565 format

typedef struct {
    int x1;
    int y1;
    int x2;
    int y2;
    uint16_t color;
} Line;

void drawLine(uint16_t *fbp, int x1, int y1, int x2, int y2, uint16_t color) {
    // Bresenham's line algorithm to draw a line
    int dx = abs(x2 - x1);
    int dy = abs(y2 - y1);
    int sx = x1 < x2 ? 1 : -1;
    int sy = y1 < y2 ? 1 : -1;
    int err = (dx > dy ? dx : -dy) / 2;
    int e2;

    while (1) {
        drawPixel(fbp, x1, y1, color);
        if (x1 == x2 && y1 == y2) break;
        e2 = err;
        if (e2 > -dx) { err -= dy; x1 += sx; }
        if (e2 < dy) { err += dx; y1 += sy; }
    }
}

void drawPixel(uint16_t *fbp, int x, int y, uint16_t color) {
    int location = x + y * WIDTH;
    *(fbp + location) = color;
}

void parseSVG(const char *filename, Line *lines, int *numLines) {
    xmlDocPtr doc;
    xmlNodePtr cur;

    doc = xmlParseFile(filename);

    if (doc == NULL) {
        fprintf(stderr, "Failed to parse SVG file.\n");
        return;
    }

    cur = xmlDocGetRootElement(doc);

    if (cur == NULL) {
        fprintf(stderr, "Empty SVG file.\n");
        xmlFreeDoc(doc);
        return;
    }

    // Iterate through XML tree to extract line coordinates
    int count = 0;
    for (cur = cur->xmlChildrenNode; cur != NULL; cur = cur->next) {
        if (cur->type == XML_ELEMENT_NODE && xmlStrcmp(cur->name, (const xmlChar *)"line") == 0) {
            xmlChar *x1 = xmlGetProp(cur, (const xmlChar *)"x1");
            xmlChar *y1 = xmlGetProp(cur, (const xmlChar *)"y1");
            xmlChar *x2 = xmlGetProp(cur, (const xmlChar *)"x2");
            xmlChar *y2 = xmlGetProp(cur, (const xmlChar *)"y2");

            if (x1 != NULL && y1 != NULL && x2 != NULL && y2 != NULL) {
                lines[count].x1 = atoi((const char *)x1);
                lines[count].y1 = atoi((const char *)y1);
                lines[count].x2 = atoi((const char *)x2);
                lines[count].y2 = atoi((const char *)y2);
                lines[count].color = 0x07E0;  // Green color in RGB565
                count++;
            }

            xmlFree(x1);
            xmlFree(y1);
            xmlFree(x2);
            xmlFree(y2);
        }
    }

    *numLines = count;

    xmlFreeDoc(doc);
    xmlCleanupParser();
}

int main() {
    int fbfd = open(FB_DEVICE, O_RDWR);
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

    int screensize = vinfo.yres_virtual * vinfo.xres_virtual * vinfo.bits_per_pixel / 8;
    uint16_t *fbp = (uint16_t *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if ((intptr_t)fbp == -1) {
        perror("Error mapping framebuffer to memory");
        close(fbfd);
        return 1;
    }

    // Parse SVG file and get line information
    Line lines[100];  // Assuming max 100 lines for simplicity
    int numLines = 0;
    parseSVG("lines.svg", lines, &numLines);

    // Draw lines on framebuffer
    for (int i = 0; i < numLines; i++) {
        drawLine(fbp, lines[i].x1, lines[i].y1, lines[i].x2, lines[i].y2, lines[i].color);
    }

    // Clean up
    munmap(fbp, screensize);
    close(fbfd);

    return 0;
}

