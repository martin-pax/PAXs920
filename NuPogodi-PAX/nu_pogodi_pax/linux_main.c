#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <string.h>
#include <time.h>
#include <linux/input.h>
#include <termios.h>
#include <errno.h>

#include "device/def.h"
#include "device/system.h"
#include "device/graphic.h"
#include "device/rom.h"

#ifndef __in_flash
#define __in_flash()
#endif
#include "data/o.h"

static int fb_fd = -1;
static void *fb_ptr = NULL;
static size_t fb_size = 0;
static int fb_stride_pixels = 0;
static int fb_bpp = 0;
static int keypad_fd = -1; // keypad input device
struct input_event ev0[64];

volatile int keypressed = 0;

/*
 Handle Linux keyboard events naturally (not for emulator)
*/
int inkey()
{
    struct input_event ev;
    ssize_t rd;

    /* Read events until we find a key press (EV_KEY with value 1),
         or until there is no data (non-blocking read). This avoids
         returning -1 for non-key events (EV_SYN, etc.) and makes the
         function idempotent when called multiple times per loop. */
    while (1) {
        rd = read(keypad_fd, &ev, sizeof(ev));
        if (rd <= 0) {
            if (rd < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                return 0; /* no data available */
            return 0; /* EOF or other read error treat as no key */
        }

        if (rd < (ssize_t)sizeof(ev)) {
            /* Partial read - ignore */
            continue;
        }

        if (ev.type != EV_KEY) {
            /* ignore non-key events */
            continue;
        }

        /* ignore weird values, only treat a key *press* (value==1) as a key */
    #ifdef DEBUG
        if (ev.value == 1) {
        /* store the last key for other modules; callers may also return it */
        keypressed = ev.code;
    #else
        if (ev.value == 1) {
    #endif
#ifdef DEBUG
            printf("Key code: %d \n", ev.code);
            fflush(stdout);
#endif
        return ev.code;
        }

        /* otherwise (release/value==0 or other) keep looping */
    }

/* Return codes:
  2 - key 1
  3 - key 2
  4 - key 3
  5 - key 4
  6 - key 5
  7 - key 6
  8 - key 7
  9 - key 8
 10 - key 9
 11 - key 0
 69 - Alpha
102 - Func 
 14 - Back (YELLOW)
 28 - Enter (GREEN)
223 - ESC (red)
*/
}

static int fb_open_map(const char *path) {
    fb_fd = open(path, O_RDWR);
    if (fb_fd < 0) { perror("open framebuffer"); return -1; }

    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) { perror("FBIOGET_VSCREENINFO"); return -1; }
    if (ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo) < 0) { perror("FBIOGET_FSCREENINFO"); return -1; }

    if (vinfo.bits_per_pixel != 16 && vinfo.bits_per_pixel != 32) {
        fprintf(stderr, "Unsupported bpp: %u (need 16bpp RGB565 or 32bpp RGBA8888)\n", vinfo.bits_per_pixel);
        return -1;
    }
    fb_bpp = vinfo.bits_per_pixel;
    fb_stride_pixels = finfo.line_length / (fb_bpp / 8);
    fb_size = finfo.smem_len;
    fb_ptr = mmap(0, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb_ptr == MAP_FAILED) { perror("mmap"); fb_ptr = NULL; return -1; }
    return 0;
}

static void fb_unmap_close(void) {
    if (fb_ptr && fb_ptr != MAP_FAILED) munmap(fb_ptr, fb_size);
    if (fb_fd >= 0) close(fb_fd);
    fb_ptr = NULL; fb_fd = -1;
}

static void blit_320x240(uint16_t *src) {
    if (fb_bpp == 16) {
        // Direct copy for 16bpp RGB565
        uint16_t *fb16 = (uint16_t *)fb_ptr;
        for (int y = 0; y < GW_LCD_HEIGHT; ++y) {
            memcpy(&fb16[y * fb_stride_pixels], &src[y * GW_LCD_WIDTH], GW_LCD_WIDTH * 2);
        }
    } else if (fb_bpp == 32) {
        // Convert RGB565 to RGBA8888 for 32bpp
        uint32_t *fb32 = (uint32_t *)fb_ptr;
        for (int y = 0; y < GW_LCD_HEIGHT; ++y) {
            for (int x = 0; x < GW_LCD_WIDTH; ++x) {
                uint16_t rgb565 = src[y * GW_LCD_WIDTH + x];
                // Extract RGB components from RGB565
                uint8_t r = ((rgb565 & 0xF800) >> 11) << 3; // 5 bits -> 8 bits
                uint8_t g = ((rgb565 & 0x07E0) >> 5) << 2;  // 6 bits -> 8 bits  
                uint8_t b = (rgb565 & 0x001F) << 3;         // 5 bits -> 8 bits
                // Combine into RGBA8888 (assuming BGRA byte order for most systems)
                fb32[y * fb_stride_pixels + x] = (0xFF << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }
}

//int main(int argc, char **argv) 
int _init()
{
    int argc = 1;
    char *argv[] = { "npgd", NULL };
    printf("NPGD Linux Framebuffer Emulator\n");
    fflush(stdout);

    if (fb_open_map("/dev/fb") < 0 && fb_open_map("/dev/fb0") < 0) {
        fprintf(stderr, "Could not open /dev/fb or /dev/fb0\n");
        return 1;
    }
    if (init(argc, argv) != 0) { fprintf(stderr, "init failed\n"); return 1; }
    if (!romloader((const u8*)o_data, sizeof(o_data))) { fprintf(stderr, "ROM load failed\n"); return 1; }

    printf("Starting main loop...\n");
    fflush(stdout);

    int i;
	keypad_fd = open ("/dev/keypad", O_RDWR);
  	i = fcntl(keypad_fd, F_GETFL,0);
  	fcntl(keypad_fd, F_SETFL, i| O_NONBLOCK);
    printf("Keypad opened\n");
    fflush(stdout);  
    
    //klavesnice init
    /*
            const char * name = "/dev/tty1";
            FILE * filePointer = stdin;
            int fileDescriptor;
            struct timeval timeout;
            struct termios term;
            fd_set rdset;
            int result, iCycle, nCycles = 10;
            char c;

            filePointer = filePointer = fopen( name , "r" );
            if( !filePointer ) return fprintf( stderr, "failed to open %s", name );
            fileDescriptor = fileno( filePointer );
            setvbuf( filePointer, NULL, _IONBF, 0 ); */
			/* preferred convenience
			cfmakeraw(&term);
			term.c_cc[VMIN]  = 1;
			term.c_cc[VTIME] = 0;
			*/
			/* or manual (same effect) */
            /*
			term.c_lflag &= ~ICANON;
			term.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
			term.c_oflag &= ~OPOST;
			term.c_cflag &= ~(CSIZE | PARENB);
			term.c_cflag |= CS8;
			term.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
			term.c_cc[VMIN]  = 0;
			term.c_cc[VTIME] = 0;
            tcsetattr( fileDescriptor, TCSANOW, &term );
    */
            //keyinit konec
    
    extern void device_start(void);
    extern void device_reset(void);
    device_start();
    device_reset();

    static uint16_t backbuf[GW_LCD_WIDTH * GW_LCD_HEIGHT];
    struct timespec ts = { .tv_sec = 0, .tv_nsec = 8 * 1000 * 1000 }; // ~125 Hz
    while (1) {
        int i = inkey();
		if (i == 223) {
			break;
		} else {
            keypressed = i;
        }
        system_run(SYS_FREQ / 128);
        render_to_framebuffer(backbuf);
        blit_320x240(backbuf);
        nanosleep(&ts, NULL);
    }

    fb_unmap_close();
    return 0;
}
