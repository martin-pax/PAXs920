// -----------------------------------------------------------------------------
// PAX S920 – Internetové rádio – STEREO 32000 Hz (stable) s GRAFIKOU
// Rotace OPRAVENA. Text zjednodušen na ASCII.
// -----------------------------------------------------------------------------

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <linux/soundcard.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h> 

extern int usleep(unsigned int);

// --- Grafické konstanty (Vyžaduje fontCZ.h) ---
#include "fontCZ.h" 
#define FONT_WIDTH 5
#define FONT_HEIGHT 7
#define FONT_SPACE 1
#define CHAR_ADVANCE (FONT_WIDTH + FONT_SPACE)
// ---------------------------------------------

// radio stream
#define HOST "ic2.smcdn.pl"
#define PORT 80
#define PATH "/4070-1.mp3"

#define INBUF_SIZE     8192
#define DSP_RATE       32000    // STABILNÍ PRO PAX
#define DSP_CH         2        // stereo

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

// Globální proměnné pro Framebuffer
static int fbfd = -1;
static uint16_t *fbp = MAP_FAILED;
static const int fb_width = 320;
static const int fb_height = 240;

// globální hlasitost (0–200 %)
static int g_volume = 100;

// -----------------------------------------------------------------------------
// PROTOTYPY
// -----------------------------------------------------------------------------
static void draw_pixel(uint16_t *buf, int x, int y, uint16_t color);
static void draw_char_scaled_vertical(uint16_t *fb_ptr, unsigned char c, int x, int y, uint16_t color, int scale);
static void draw_text_vertical(uint16_t *buf, int x, int y, const char *txt, uint16_t color, int scale);
static void apply_volume(short *pcm, int frames, int channels);
static int open_dsp(int rate, int ch);
static void write_all(int fd, const void *buf, int len);
static int open_kbd(void);
static int handle_kbd(int fd);
static int connect_stream(void);
static int skip_headers(int s, uint8_t *buf, int *out_len);
static int resample_48k_to_32k(const short *in, int samples, short *out);


// -----------------------------------------------------------------------------
// FUNKCE KRESLENÍ
// -----------------------------------------------------------------------------

static void draw_pixel(uint16_t *buf, int x, int y, uint16_t color) {
    if (x >= 0 && x < fb_width && y >= 0 && y < fb_height && buf != MAP_FAILED) {
        buf[y * fb_width + x] = color;
    }
}

// Funkce pro vykreslení znaku s otočením (vertikálně) - OPRAVENO pro správnou orientaci
static void draw_char_scaled_vertical(uint16_t *fb_ptr, unsigned char c, int x, int y, uint16_t color, int scale) {
    if (c < 32) return;
    
    const unsigned char *glyph = fontCZ + (c) * FONT_WIDTH;

    for (int i = 0; i < FONT_WIDTH; i++) { 
        for (int j = 0; j < FONT_HEIGHT; j++) { 
            if (glyph[i] & (1 << j)) {
                // Přepočet souřadnic pro ROTACI O 90 STUPŇŮ VLEVO:
                int pixel_x = x + (FONT_HEIGHT - 1 - j) * scale; 
                int pixel_y = y + i * scale;                     

                for (int sx = 0; sx < scale; sx++) {
                    for (int sy = 0; sy < scale; sy++) {
                        draw_pixel(fb_ptr, pixel_x + sx, pixel_y + sy, color);
                    }
                }
            }
        }
    }
}

// Funkce pro vykreslení textu vertikálně - OPRAVENO pro správný posun Y
static void draw_text_vertical(uint16_t *buf, int x, int y, const char *txt, uint16_t color, int scale){
    int cy = y; 
    // Po rotaci je posun mezi znaky určen původní VÝŠKOU (FONT_HEIGHT)
    int char_step = FONT_HEIGHT * scale + FONT_SPACE * scale; 

    while(*txt){
        draw_char_scaled_vertical(buf, (unsigned char)*txt, x, cy, color, scale);
        cy += char_step; 
        txt++;
    }
}


// -----------------------------------------------------------------------------
// FUNKCE AUDIO/SÍŤ (Shodné s předchozí verzí)
// -----------------------------------------------------------------------------
static void apply_volume(short *pcm, int frames, int channels)
{
    if (g_volume == 100) return;
    int vol = g_volume;
    int total = frames * channels;
    for (int i = 0; i < total; i++) {
        int v = pcm[i];
        v = (v * vol) / 100;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        pcm[i] = (short)v;
    }
}

static int open_dsp(int rate, int ch) {
    int fd = open("/dev/snd/dsp", O_WRONLY);
    if (fd < 0) fd = open("/dev/dsp", O_WRONLY);
    if (fd < 0) { printf("[DSP] Nelze otevrit DSP: %s\n", strerror(errno)); fflush(stdout); return -1; }
    int fmt = AFMT_S16_LE; ioctl(fd, SOUND_PCM_WRITE_BITS, &fmt);
    ioctl(fd, SOUND_PCM_WRITE_CHANNELS, &ch);
    int rr = rate; ioctl(fd, SOUND_PCM_WRITE_RATE, &rr);
    printf("[DSP] Pozadovano %d Hz stereo, DSP vraci %d Hz\n", rate, rr); fflush(stdout);
    return fd;
}

static void write_all(int fd, const void *buf, int len) {
    const uint8_t *p = buf; int left = len;
    while (left > 0) {
        ssize_t n = write(fd, p, (size_t)left);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) { usleep(1000); continue; }
            printf("[DSP] write error: %s\n", strerror(errno)); fflush(stdout); return;
        }
        if (n == 0) { usleep(1000); continue; }
        left -= (int)n; p += n;
    }
}

static int open_kbd(void) {
    int fd = open("/dev/tty0", O_RDONLY | O_NONBLOCK);
    if (fd >= 0) printf("[KBD] '0'/'1' ukonci prehravani, '3' +hlas, '9' -hlas.\n");
    else printf("[KBD] /dev/tty0 FAIL\n"); fflush(stdout); return fd;
}

static int handle_kbd(int fd) {
    if (fd < 0) return 0;
    char c; ssize_t n = read(fd, &c, 1);
    if (n > 0) {
        printf("[KBD] Stisk '%c' (%d)\n", (c>=32&&c<127?c:'.'), (int)c); fflush(stdout);
        if (c=='0' || c=='1') return 1;
        if (c=='3') { if (g_volume < 200) g_volume += 5; printf("[VOL] %d%%\n", g_volume); fflush(stdout); }
        else if (c=='9') { if (g_volume > 0) g_volume -= 5; printf("[VOL] %d%%\n", g_volume); fflush(stdout); }
    }
    return 0;
}

static int connect_stream(void) {
    struct hostent *he = gethostbyname(HOST); if (!he) { printf("[NET] DNS FAIL\n"); fflush(stdout); return -1; }
    unsigned char *ip = (unsigned char*)he->h_addr_list[0]; struct in_addr inaddr; memcpy(&inaddr.s_addr, ip, 4);
    printf("[NET] %s -> %s\n", HOST, inet_ntoa(inaddr));
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr; addr.sin_family = AF_INET; addr.sin_port = htons(PORT); memcpy(&addr.sin_addr, ip, 4);
    if (connect(s, (void*)&addr, sizeof(addr)) < 0) { printf("[NET] connect FAIL: %s\n", strerror(errno)); fflush(stdout); close(s); return -1; }
    char req[256]; int len = snprintf(req, sizeof(req), "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: PAX-RADIO\r\nConnection: close\r\n\r\n", PATH, HOST);
    write_all(s, req, len); printf("[NET] Pozadavek odeslan.\n"); fflush(stdout); return s;
}

static int skip_headers(int s, uint8_t *buf, int *out_len) {
    int len=0; int hdr_end=-1;
    while (1) {
        ssize_t n = read(s, buf+len, INBUF_SIZE-len);
        if (n<=0) return -1; len += (int)n;
        for (int i=0;i+3<len;i++) { if (buf[i]=='\r'&&buf[i+1]=='\n'&&buf[i+2]=='\r'&&buf[i+3]=='\n') { hdr_end = i+4; break; } }
        if (hdr_end>=0) break;
    }
    buf[hdr_end] = 0; printf("----- HEADER BEGIN -----\n%s\n----- HEADER END -----\n", buf); fflush(stdout);
    int remain = len - hdr_end; memmove(buf, buf+hdr_end, remain); *out_len = remain; return 0;
}

static int resample_48k_to_32k(const short *in, int samples, short *out) {
    int out_n = 0; int i = 0;
    while (i + 2 < samples) {
        out[out_n*2+0] = in[i*2+0]; out[out_n*2+1] = in[i*2+1]; out_n++; i++;
        out[out_n*2+0] = (in[i*2+0] + in[(i+1)*2+0]) / 2;
        out[out_n*2+1] = (in[i*2+1] + in[(i+1)*2+1]) / 2;
        out_n++; i += 2;
    }
    return out_n;
}

// -----------------------------------------------------------------------------
// MAIN – _init()
// -----------------------------------------------------------------------------
void _init(void)
{
    printf("[RADIO] Start: STEREO 32000 Hz (Optimalizovano pro PAX)\n");
    
    // --- FRAMEBUFFER INIT ---
    srand(time(NULL)); 
    fbfd = open("/dev/fb", O_RDWR);
    if (fbfd >= 0) {
        size_t fb_size = (size_t)fb_width * fb_height * 2;
        fbp = (uint16_t*)mmap(0, fb_size, PROT_READ|PROT_WRITE, MAP_SHARED, fbfd, 0);
        if (fbp != MAP_FAILED) {
            // *** KLÍČOVÝ KROK 1: Smazání /dev/fb (vymazání bufferu černou barvou) ***
            memset(fbp, 0, fb_size);
            printf("[FB] Framebuffer inicializovan a vymazan.\n");
            
            // *** KLÍČOVÝ KROK 2: Vykreslení textu "RADIO KRAKOW" NA VÝŠKU (ASCII) ***
            // Bezpečné ASCII pro maximální kompatibilitu s jednoduchými fonty.
            const char *title_ascii = "Krakow"; 
            
            int scale = 4; 
            // X-pozice je X-osa pro VŠECHNY znaky. Nastavíme blízko levého okraje.
            int x_pos = 20; 
            // Y-pozice je počátek svislého textu.
            int y_pos = 10; 

            // Barva: Jasně žlutá (0xFFE0 v RGB565)
            draw_text_vertical(fbp, x_pos, y_pos, title_ascii, 0xFFE0, scale); 

        } else {
            printf("[FB] mmap FAIL.\n"); close(fbfd); fbfd = -1;
        }
    } else {
        printf("[FB] Nelze otevrit /dev/fb. Pokracuji bez grafiky.\n");
    }
    fflush(stdout);
    // -------------------------

    int s = connect_stream();
    if (s < 0) {
        if (fbp != MAP_FAILED) munmap(fbp, (size_t)fb_width * fb_height * 2);
        if (fbfd >= 0) close(fbfd); return;
    }

    uint8_t buf[INBUF_SIZE]; int buf_len;
    if (skip_headers(s, buf, &buf_len) < 0) { 
        if (fbp != MAP_FAILED) munmap(fbp, (size_t)fb_width * fb_height * 2);
        if (fbfd >= 0) close(fbfd); close(s); return; 
    }

    int kbd = open_kbd();
    mp3dec_t dec; mp3dec_init(&dec);
    short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    short outbuf[MINIMP3_MAX_SAMPLES_PER_FRAME];
    mp3dec_frame_info_t fi;
    int dsp = -1;
    int frame_counter = 0; 
    const int UPDATE_RATE = 30; // 30 audio frames ≈ 1 sekunda

    printf("[RADIO] Dekoduji...\n"); fflush(stdout);

    while (1) {
        if (handle_kbd(kbd)) break;
        if (buf_len < 1024) { ssize_t n = read(s, buf+buf_len, INBUF_SIZE-buf_len); if (n<=0) break; buf_len += (int)n; }
        int samples = mp3dec_decode_frame(&dec, buf, buf_len, pcm, &fi);
        if (fi.frame_bytes == 0) continue;
        memmove(buf, buf+fi.frame_bytes, buf_len - fi.frame_bytes); buf_len -= fi.frame_bytes;
        if (samples <= 0) continue;
        if (dsp < 0) { dsp = open_dsp(DSP_RATE, DSP_CH); if (dsp < 0) break; }

        int out_samp = resample_48k_to_32k(pcm, samples, outbuf);
        apply_volume(outbuf, out_samp, DSP_CH);
        int bytes = out_samp * 2 * sizeof(short);
        write_all(dsp, outbuf, bytes);

        // --- Kreslení náhodného pixelu (cca 1x za sekundu) ---
        if (fbp != MAP_FAILED && (frame_counter % UPDATE_RATE) == 0) {
            int x = rand() % fb_width;
            int y = rand() % fb_height;
            uint16_t r = (rand() & 0x1F) << 11; 
            uint16_t g = (rand() & 0x3F) << 5;
            uint16_t b = (rand() & 0x1F);
            draw_pixel(fbp, x, y, r | g | b);
        }
        frame_counter++;
        // -----------------------------------------------------
    }

    printf("[RADIO] STOP.\n"); fflush(stdout);

    // --- Cleanup ---
    if (fbp != MAP_FAILED) munmap(fbp, (size_t)fb_width * fb_height * 2);
    if (fbfd >= 0) close(fbfd);
    if (kbd>=0) close(kbd);
    if (dsp>=0) close(dsp);
    close(s);
}
