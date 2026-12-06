#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <string.h>
#include <termios.h>

#include "z80emu.c"
#include "zxem.h"
#include "PMI80_rom.h"
#include "megaROM2.h"
#include "img.h"

unsigned char *memory;
char *fbp = 0;
struct fb_var_screeninfo vinfo;
struct fb_fix_screeninfo finfo;
int oldC = 255;
unsigned char LEDcontrol = 0;
unsigned char prevValues[10] = {255, 255, 255, 255, 255, 255, 255, 255, 255, 255};

// Barvy RGB565
#define RED 0xF800
#define TMA 0x0841 

// Pomocné makro pro extrémně rychlý zápis pixelu na statickou pozici
#define DRAW_PIXEL(x, y, color) \
    *((unsigned short int*)(fbp + ((x) * 2 + (y) * finfo.line_length))) = color

// Optimalizované kreslení segmentů (přímý zápis bez funkcí)
void fast_display(int value, int seq) {
    if (prevValues[seq] == (unsigned char)value) return;
    
    int base_y = seq * 27;
    int color;

    // Segment A (A1 + A2)
    color = (~value & 0x01) ? RED : TMA;
    for (int i = 4; i < 20; i++) {
        if (i == 11 || i == 12) continue;
        DRAW_PIXEL(319, base_y + i, color);
        DRAW_PIXEL(318, base_y + i, color);
    }

    // Segment B
    color = (~value & 0x02) ? RED : TMA;
    for (int i = 294; i < 317; i++) DRAW_PIXEL(i, base_y + 22, color);

    // Segment C
    color = (~value & 0x04) ? RED : TMA;
    for (int i = 267; i < 290; i++) DRAW_PIXEL(i, base_y + 22, color);

    // Segment D
    color = (~value & 0x08) ? RED : TMA;
    for (int i = 4; i < 20; i++) {
        if (i == 11 || i == 12 || i == 13) continue;
        DRAW_PIXEL(264, base_y + i, color);
    }

    // Segment E
    color = (~value & 0x10) ? RED : TMA;
    for (int i = 267; i < 290; i++) DRAW_PIXEL(i, base_y + 2, color);

    // Segment F
    color = (~value & 0x20) ? RED : TMA;
    for (int i = 294; i < 317; i++) DRAW_PIXEL(i, base_y + 2, color);

    // Segment G
    color = (~value & 0x40) ? RED : TMA;
    for (int i = 5; i < 19; i++) {
        if (i > 10 && i < 14) continue;
        DRAW_PIXEL(291, base_y + i, color);
    }

    prevValues[seq] = (unsigned char)value;
}

void zxout(int port, int value) {
    port &= 0xFF;
    if (port == 0xFA) LEDcontrol = value & 0x0F;
    else if (port == 0xF8) {
        if (LEDcontrol >= 0x07 && LEDcontrol <= 0x0F) 
            fast_display(value, 0x0F - LEDcontrol);
    }
}

int zxin(int port) {
    if ((port & 0xFF) == 0xFA) {
        int ret = 0xFF;
        if (LEDcontrol == 0x0c && oldC == 127) ret = 0x97;
        else if (LEDcontrol == 0x07 && oldC == 13) ret = 0xA7;
        else if (LEDcontrol == 0x0f && oldC == 48) ret = 0xB7;
        else if (LEDcontrol == 0x0e && oldC == 52) ret = 0xB7;
        
        // oldC = 255; // Volitelně mazat po přečtení
        return ret;
    }
    return 0xFF;
}

int main() {
    // 1. Inicializace FB
    int fbfd = open("/dev/fb0", O_RDWR); // Zkus fb0 místo fb
    if (fbfd < 0) fbfd = open("/dev/fb", O_RDWR);
    
    ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo);
    ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo);
    fbp = (char *)mmap(0, vinfo.xres * vinfo.yres * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);

    // 2. Jednorázové vykreslení pozadí
    for (int y = 0; y < 240; y++) {
        for (int x = 0; x < 260; x++) {
            int pos = ((260 - x) * 240 + y);
            DRAW_PIXEL(x, y, (img_data[pos*3] << 11 | img_data[pos*3+1] << 5 | img_data[pos*3+2]));
        }
    }

    // 3. Inicializace Z80
    memory = (unsigned char *)malloc(0x10000);
    memset(memory, 0, 0x10000);
    memcpy(memory, ROM, 1024);
    memcpy(memory + 0x400, ROM2 + 0x400, 1024);

    Z80_STATE state;
    Z80Reset(&state);
    state.pc = 0x0000;

    // 4. Nastavení neblokující klávesnice
    struct termios term;
    tcgetattr(0, &term);
    term.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(0, TCSANOW, &term);
    int flags = fcntl(0, F_GETFL, 0);
    fcntl(0, F_SETFL, flags | O_NONBLOCK);

    // 5. Hlavní smyčka s vysokým výkonem
    while (1) {
        // Vykoná 20 000 instrukcí najednou - to dramaticky zrychlí emulaci
        Z80Emulate(&state, 20000, NULL);

        // Čtení klávesy jen jednou za čas
        unsigned char k;
        if (read(0, &k, 1) > 0) {
            if (k == 3) break; // Ctrl+C
            oldC = k;
        }
    }

    tcgetattr(0, &term);
    term.c_lflag |= (ICANON | ECHO);
    tcsetattr(0, TCSANOW, &term);
    return 0;
}

