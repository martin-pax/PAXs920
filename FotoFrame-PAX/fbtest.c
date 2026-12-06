
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/mman.h>

#include <stdint.h>
#include <sys/ioctl.h>

#define SCREEN_WIDTH 320
#define SCREEN_HEIGHT 240
#define PIXEL_SIZE 2  // 16-bit color (RGB565)
#define MAX_LINE_LEN 1024


uint16_t *framebuffer;

typedef struct {
    int x, y, size;
    
    uint16_t color;
} Cube;



// Funkce pro vymazání obsahu framebufferu
void clear_framebuffer(uint8_t *buffer, int size) {
    for (int i = 0; i < size; i++) {
        buffer[i] = 0xFFFF;  // Nastavení každého prvku bufferu na hodnotu 0 (black)
    }
} 

void put_pixel(uint16_t *buffer, int x, int y, uint16_t color) {
    int location = x + y * SCREEN_WIDTH;
    buffer[location] = color;
}

void draw_filled_rect(uint16_t *buffer, int x, int y, int w, int h, uint16_t color) {
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) {
            put_pixel(buffer, i, j, color);
        }
    }
}


void draw_line(uint16_t *buffer, int x1, int y1, int x2, int y2, uint16_t color) {
    int dx = abs(x2 - x1);
    int dy = abs(y2 - y1);
    int sx = x1 < x2 ? 1 : -1;
    int sy = y1 < y2 ? 1 : -1;
    int err = (dx > dy ? dx : -dy) / 2;
    int e2;

    while (1) {
        put_pixel(buffer, x1, y1, color);
        if (x1 == x2 && y1 == y2) break;
        e2 = err;
        if (e2 > -dx) { err -= dy; x1 += sx; }
        if (e2 < dy) { err += dx; y1 += sy; }
    }
}

// Struktura pro uložení souřadnic úsečky
typedef struct {
    double x1, y1, x2, y2;
} Line;

// Funkce pro načtení úseček ze souboru
int load_svg(const char *filename, Line **lines, int *num_lines) {
    FILE *file = fopen(filename, "r");
    if (file == NULL) {
        fprintf(stderr, "Chyba: Nelze otevřít soubor %s\n", filename);
        return 0;
    }

    char line[MAX_LINE_LEN];
    *num_lines = 0;
    *lines = NULL;

    while (fgets(line, MAX_LINE_LEN, file) != NULL) {
        // Hledáme řádky obsahující informace o úsečkách
        if (strstr(line, "<path d=\"M") != NULL && strstr(line, "L") != NULL) {
            // Nalezena úsečka, zpracujeme souřadnice
            Line new_line;
            int res = sscanf(line, "<path d=\"M%lf %lfL%lf %lf\"", &new_line.x1, &new_line.y1, &new_line.x2, &new_line.y2);
            if (res == 4) {
                // Přidáme novou úsečku do seznamu
                (*num_lines)++;
                *lines = realloc(*lines, (*num_lines) * sizeof(Line));
                if (*lines == NULL) {
                    fclose(file);
                    return 0;
                }
                (*lines)[*num_lines - 1] = new_line;
            }
        }
    }

    fclose(file);
    return 1;
}

void draw_svg(uint16_t *framebuffer,const char *filename) {


    Line *lines;
    int num_lines;

    // Načtení úseček ze souboru SVG
    if (!load_svg(filename, &lines, &num_lines)) {
        fprintf(stderr, "Chyba: Nepodařilo se načíst úsečky ze souboru %s\n", filename);
        return 1;
    }
//vypocet zoom
double maxX = 0;
double minX = 240;
double maxY = 0;
double minY = 320;
    // hledn9 maxim a mimin
    for (int i = 0; i < num_lines; i++) {
       if (lines[i].x1 > maxX) maxX = lines[i].x1;
       if (lines[i].x2 > maxX) maxX = lines[i].x2;
       if (lines[i].x1 < maxX) minX = lines[i].x1;
       if (lines[i].x2 < maxX) minX = lines[i].x2;
       if (lines[i].y1 > maxY) maxY = lines[i].y1;
       if (lines[i].y2 > maxY) maxY = lines[i].y2;
       if (lines[i].y1 < maxY) minY = lines[i].y1;
       if (lines[i].y2 < maxY) minY = lines[i].y2;
 }
        printf("Název souboru: %s\n", filename);    
        printf("max  x = %.2f, y = %.2f, min x = %.2f, y = %.2f\n" ,maxX, maxY, minX, minY);
        printf("zoom  maxX-minX = %.2f, maxY-minY = %.2f, zoom x = %.2f, zoom y  = %.2f\n" ,maxX-minX, maxY-minY, 360/(maxX-minX), 240/(maxY-minY));
           
  double zoom = 240/(maxY-minY); 
  if ( zoom > (360/(maxX-minX))) zoom = 360/(maxX-minX);

      printf("zoom  = %.2f\n",zoom); 
     fflush(stdout);   
    // Vykreslení načtených úseček
    for (int i = 0; i < num_lines; i++) {
   // Přetypování hodnot z double na int
        int x1 = (int)((lines[i].x1-minX)*zoom);
        int y1 = (int)((lines[i].y1-minY)*zoom);
        int x2 = (int)((lines[i].x2-minX)*zoom);
        int y2 = (int)((lines[i].y2-minY)*zoom);

        // Volání funkce draw_line() s přetypovanými hodnotami
        draw_line( framebuffer , x1, y1, x2, y2, 0);

  //        printf("Drawing line from (%.2f, %.2f) to (%.2f, %.2f) with color '%s'\n",lines[i].x1, lines[i].y1, lines[i].x2, lines[i].y2, 0xffff);
  //        printf("Drawing line from (%.2f, %.2f) to (%.2f, %.2f) with color '%s'\n",x1, y1, x2, y2, 0xffff);
    //       printf("Line %d: x1 = %d, y1 = %d, x2 = %d, y2 = %d\n", i ,x1, y1, x2, y2, 0xffff);
    //      fflush(stdout);      
    }

    // Uvolnění paměti
    free(lines);
    return;
    }

void draw_cube(uint16_t *buffer, int x, int y, int size, uint16_t color) {
    // Top face (filled rectangle)
    draw_filled_rect(buffer, x, y, size, size, color);

    // Left face (outline)
    draw_filled_rect(buffer, x - size / 2, y + size, size, size, color);

    // Right face (outline)
    draw_filled_rect(buffer, x + size / 2, y + size, size, size, color);

    // Front face (lines connecting top face with left and right faces)
    for (int i = 0; i < size; i++) {
        put_pixel(buffer, x, y + i, color); // Vertical line
        put_pixel(buffer, x - size / 2 + i, y + size, color); // Bottom-left diagonal line
        put_pixel(buffer, x + size / 2 - i, y + size, color); // Bottom-right diagonal line
    }
}

int _init() {
    int fbfd = open("/dev/fb", O_RDWR);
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

    size_t screensize = vinfo.yres_virtual * vinfo.xres_virtual * PIXEL_SIZE;
   

    uint16_t *framebuffer = (uint16_t *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (framebuffer == MAP_FAILED) {
        perror("Error mapping framebuffer");
        close(fbfd);
        return 1;
    }
     // vymazání obsahu framebufferu
    clear_framebuffer(framebuffer, screensize) ;


    draw_svg(framebuffer,"data.svg");
    sleep(5);
    draw_svg(framebuffer,"room.svg");
/*
 // Draw random lines on the framebuffer
    srand(time(NULL));  // Inicializace generátoru náhodných čísel
    num_lines = 10;  // Number of random lines to draw

    for (int i = 0; i < num_lines; i++) {
        // Generate random coordinates for the line
        int x1 = rand() % SCREEN_WIDTH;
        int y1 = rand() % SCREEN_HEIGHT;
        int x2 = rand() % SCREEN_WIDTH;
        int y2 = rand() % SCREEN_HEIGHT;

        // Generate random color (RGB565 format)
        uint16_t color = rand() % 0xFFFF;

        // Draw the random line
        draw_line(framebuffer, x1, y1, x2, y2, color);
    }

*/
    // Unmap framebuffer
    munmap(framebuffer, screensize);
    close(fbfd);

    return 0;
}

