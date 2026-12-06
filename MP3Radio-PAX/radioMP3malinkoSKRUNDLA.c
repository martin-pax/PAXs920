// pax_radio_fixed.c
// PAX S920 – Internetové rádio – STEREO 32000 Hz (upraveno)

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <time.h>
#include <string.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <linux/soundcard.h>
#include <sys/ioctl.h>

extern int usleep(unsigned int);

// radio stream
#define HOST "ic2.smcdn.pl"
#define PORT 80
#define PATH "/4070-1.mp3"

#define INBUF_SIZE   8192
#define DSP_RATE     32000     // ← STABILNÍ PRO PAX
#define DSP_CH       2         // stereo
#define AUDIO_USLEEP 10

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

// globální hlasitost (0–200 %)
static int g_volume = 100;

// jednoduchý 8x8 font (krácený, přidán v kódu uživatele)
static const uint8_t font8x8_basic[128][8] = {
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, // 00
    /* ... (zkráceno pro přehlednost, použijte původní definici z vašeho kódu) ... */
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, // space
    { 0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00 }, // !
    { 0x36,0x36,0x00,0x00,0x00,0x00,0x00,0x00 }, // "
    { 0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00 }, // #
    { 0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00 }, // $
    { 0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00 }, // %
    { 0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00 }, // &
    { 0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00 }, // '
    { 0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00 }, // (
    { 0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00 }, // )
    { 0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00 }, // *
    { 0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00 }, // +
    { 0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06 }, // ,
    { 0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00 }, // -
    { 0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00 }, // .
    { 0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00 }, // /
    { 0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00 }, // 0
    { 0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00 }, // 1
    { 0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00 }, // 2
    { 0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00 }, // 3
    { 0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00 }, // 4
    { 0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00 }, // 5
    { 0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00 }, // 6
    { 0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00 }, // 7
    { 0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00 }, // 8
    { 0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00 }, // 9
    /* doplňte ostatní znaky dle potřeby */
};

// framebuffer params
uint8_t *fbp = NULL;
int fbfd;
int stride = 640;     // 320 * 2 bajty
int fb_width  = 320;
int fb_height = 480;

#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 480
#define BPP 2 // bytes per pixel (RGB565)

// barvy (RGB565)
#define RGB565(r,g,b) (uint16_t)( ((r>>3)<<11) | ((g>>2)<<5) | (b>>3) )
#define COLOR_BLACK RGB565(0,0,0)
#define COLOR_WHITE RGB565(255,255,255)
#define COLOR_GREEN RGB565(0,255,0)
#define COLOR_CYAN  RGB565(0,255,255)
#define COLOR_RED   RGB565(255,0,0)

// jednoduché čtení baterky
static int read_battery(int *percent, char *status, size_t status_sz)
{
    if (percent) *percent = -1;
    if (status && status_sz) status[0] = 0;

    FILE *f = fopen("/sys/class/power_supply/battery/capacity", "r");
    if (f) {
        char line[64];
        if (fgets(line, sizeof(line), f)) {
            if (percent) *percent = atoi(line);
        }
        fclose(f);
    }

    f = fopen("/sys/class/power_supply/battery/status", "r");
    if (f && status && status_sz > 1) {
        if (fgets(status, status_sz, f)) {
            size_t l = strlen(status);
            if (l && (status[l-1] == '\n' || status[l-1] == '\r'))
                status[l-1] = 0;
        }
        fclose(f);
    }
    return 0;
}

// aplikace hlasitosti na PCM buffer (interleaved stereo)
static void apply_volume(short *pcm, int frames, int channels)
{
    if (g_volume == 100) return;   // nic neškálujeme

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

// open DSP
static int open_dsp(int rate, int ch) {
    int fd = open("/dev/snd/dsp", O_WRONLY);
    if (fd < 0)
        fd = open("/dev/dsp", O_WRONLY);

    if (fd < 0) {
        printf("[DSP] Nelze otevrit DSP: %s\n", strerror(errno));
        fflush(stdout);
        return -1;
    }

    int fmt = AFMT_S16_LE;
    ioctl(fd, SOUND_PCM_WRITE_BITS, &fmt);

    ioctl(fd, SOUND_PCM_WRITE_CHANNELS, &ch);

    int rr = rate;
    ioctl(fd, SOUND_PCM_WRITE_RATE, &rr);

    printf("[DSP] Pozadovano %d Hz stereo, DSP vraci %d Hz\n", rate, rr);
    fflush(stdout);

    return fd;
}

// write_all
static void write_all(int fd, const void *buf, int len) {
    const uint8_t *p = buf;
    int left = len;
    while (left > 0) {
        int n = write(fd, p, left);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) {
                usleep(1000);
                continue;
            }
            printf("[DSP] write error: %s\n", strerror(errno));
            fflush(stdout);
            return;
        }
        if (n == 0) {
            usleep(1000);
            continue;
        }
        left -= n;
        p += n;
    }
}

// open keyboard
static int open_kbd(void) {
    int fd = open("/dev/tty0", O_RDONLY | O_NONBLOCK);
    if (fd >= 0)
        printf("[KBD] '0'/'1' ukonci prehravani, '3' +hlas, '9' -hlas.\n");
    else
        printf("[KBD] /dev/tty0 FAIL\n");
    fflush(stdout);
    return fd;
}

// vrací 1 = stop, 0 = pokračovat
static int handle_kbd(int fd) {
    if (fd < 0) return 0;
    char c;
    int n = read(fd, &c, 1);
    if (n > 0) {
        printf("[KBD] Stisk '%c' (%d)\n", (c>=32&&c<127?c:'.'), (int)c);
        fflush(stdout);

        if (c=='0' || c=='1') return 1;

        if (c=='3') {
            if (g_volume < 200) g_volume += 5;
            printf("[VOL] %d%%\n", g_volume);
            fflush(stdout);
        } else
        if (c=='9') {
            if (g_volume > 0) g_volume -= 5;
            printf("[VOL] %d%%\n", g_volume);
            fflush(stdout);
        }
    }
    return 0;
}

// connect
static int connect_stream(void) {
    struct hostent *he = gethostbyname(HOST);
    if (!he) {
        printf("[NET] DNS FAIL\n");
        fflush(stdout);
        return -1;
    }

    unsigned char *ip = (unsigned char*)he->h_addr_list[0];
    struct in_addr inaddr;
    memcpy(&inaddr.s_addr, ip, 4);

    printf("[NET] %s -> %s\n", HOST, inet_ntoa(inaddr));

    int s = socket(AF_INET, SOCK_STREAM, 0);

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT);
    memcpy(&addr.sin_addr, ip, 4);

    if (connect(s, (void*)&addr, sizeof(addr)) < 0) {
        printf("[NET] connect FAIL: %s\n", strerror(errno));
        fflush(stdout);
        close(s);
        return -1;
    }

    char req[256];
    int len = snprintf(req, sizeof(req),
        "GET %s HTTP/1.0\r\n"
        "Host: %s\r\n"
        "User-Agent: PAX-RADIO\r\n"
        "Connection: close\r\n\r\n",
        PATH, HOST);

    write_all(s, req, len);

    printf("[NET] Pozadavek odeslan.\n");
    fflush(stdout);
    return s;
}

// skip headers
static int skip_headers(int s, uint8_t *buf, int *out_len) {
    int len=0;
    int hdr_end=-1;

    while (1) {
        int n = read(s, buf+len, INBUF_SIZE-len);
        if (n<=0) return -1;
        len += n;

        for (int i=0;i+3<len;i++) {
            if (buf[i]=='\r'&&buf[i+1]=='\n'&&buf[i+2]=='\r'&&buf[i+3]=='\n') {
                hdr_end = i+4;
                break;
            }
        }
        if (hdr_end>=0) break;
    }

    if (hdr_end >= INBUF_SIZE) return -1;
    buf[hdr_end] = 0;
    printf("----- HEADER BEGIN -----\n%s\n----- HEADER END -----\n", buf);
    fflush(stdout);

    int remain = len - hdr_end;
    memmove(buf, buf+hdr_end, remain);
    *out_len = remain;
    return 0;
}

// 48k stereo -> 32k stereo (in = interleaved stereo, samples = frames (per channel))
static int resample_48k_to_32k(const short *in, int samples, short *out) {
    double step = 48000.0 / 32000.0;  // 1.5
    double pos = 0.0;
    int out_n = 0;

    while ((int)pos < samples) {
        int i = (int)pos;
        out[out_n*2+0] = in[i*2+0];
        out[out_n*2+1] = in[i*2+1];
        out_n++;
        pos += step;
    }
    return out_n; // stereo frames
}

// kreslící funkce: draw_char / draw_text (do 16bit bufferu)
static void draw_char(uint16_t *buf, int buf_w, int buf_h, int x, int y, char ch, uint16_t color)
{
    if (ch < 0 || (unsigned)ch >= 128) return;
    const uint8_t *glyph = font8x8_basic[(int)ch];
    for (int row=0; row<8; row++) {
        uint8_t bits = glyph[row];
        for (int col=0; col<8; col++) {
            if (bits & (1 << (7-col))) {
                int px = x + col;
                int py = y + row;
                if (px >= 0 && py >= 0 && px < buf_w && py < buf_h) {
                    buf[py * buf_w + px] = color;
                }
            }
        }
    }
}

static void draw_text(uint16_t *buf, int buf_w, int buf_h, int x, int y, const char *s, uint16_t color)
{
    int cx = x;
    for (const char *p = s; *p; p++) {
        draw_char(buf, buf_w, buf_h, cx, y, *p, color);
        cx += 8;
    }
}

// MAIN – _init()
void _init(void)
{
    printf("[RADIO] Start: STEREO 32000 Hz (0/1=STOP, 3=+hlas, 9=-hlas)\n");
    fflush(stdout);

    fbfd = open("/dev/fb", O_RDWR);
    if (fbfd < 0) {
        printf("Nelze otevrit /dev/fb\n");
        return;
    }

    size_t fb_size = fb_width * fb_height * 2;
    fbp = mmap(0, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);

    if (fbp == MAP_FAILED) {
        printf("mmap selhalo\n");
        close(fbfd);
        return;
    }

    // dočasný buffer pro kreslení
    uint16_t *screen_buf = malloc(fb_width * fb_height * sizeof(uint16_t));
    if (!screen_buf) {
        printf("malloc screen_buf fail\n");
        munmap(fbp, fb_size);
        close(fbfd);
        return;
    }

    // fill black
    for (int i=0;i<fb_width*fb_height;i++) screen_buf[i] = COLOR_BLACK;
    // commit initial clear
    memcpy(fbp, screen_buf, fb_size);

    printf("[FB] erase \n");
    fflush(stdout);

    int s = connect_stream();
    if (s < 0) {
        free(screen_buf);
        munmap(fbp, fb_size);
        close(fbfd);
        return;
    }

    uint8_t buf[INBUF_SIZE];
    int buf_len = 0;

    if (skip_headers(s, buf, &buf_len) < 0) {
        printf("[RADIO] Header fail\n");
        fflush(stdout);
        close(s);
        free(screen_buf);
        munmap(fbp, fb_size);
        close(fbfd);
        return;
    }

    int kbd = open_kbd();

    mp3dec_t dec;
    mp3dec_init(&dec);

    short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    short outbuf[MINIMP3_MAX_SAMPLES_PER_FRAME];

    mp3dec_frame_info_t fi;

    int dsp = -1;
    long long played = 0;

    printf("[RADIO] Dekoduji...\n");
    fflush(stdout);

    // station name (staticky - upravte podle potřeby)
    const char *STATION_NAME = "IC Radio";

    while (1) {
        if (handle_kbd(kbd)) break;

        if (buf_len < 1024) {
            int n = read(s, buf+buf_len, INBUF_SIZE-buf_len);
            if (n<=0) break;
            buf_len += n;
        }

        int samples = mp3dec_decode_frame(&dec, buf, buf_len, pcm, &fi);

        if (fi.frame_bytes == 0) continue;

        if ((size_t)fi.frame_bytes <= (size_t)buf_len) {
            memmove(buf, buf+fi.frame_bytes, buf_len - fi.frame_bytes);
            buf_len -= fi.frame_bytes;
        } else {
            buf_len = 0;
        }

        if (samples <= 0) continue;

        if (dsp < 0) {
            dsp = open_dsp(DSP_RATE, DSP_CH);
            if (dsp < 0) break;
        }

        int out_samp = resample_48k_to_32k(pcm, samples, outbuf);

        // aplikujeme hlasitost
        apply_volume(outbuf, out_samp, DSP_CH);

        int bytes = out_samp * DSP_CH * sizeof(short);

        played += out_samp;

        write_all(dsp, outbuf, bytes);
/*
        // --- vykreslení HUD ---
        // vyčistit horní část obrazovky nebo celý buffer dle potřeby
        for (int y=0; y<SCREEN_HEIGHT; y++) {
            for (int x=0; x<SCREEN_WIDTH; x++) {
                screen_buf[y * SCREEN_WIDTH + x] = COLOR_BLACK;
            }
        }

        // název stanice (uprostřed)
        char line[128];
        int len = snprintf(line, sizeof(line), "%s", STATION_NAME);
        int x = (SCREEN_WIDTH - len * 8) / 2;
        if (x < 0) x = 0;
        draw_text(screen_buf, SCREEN_WIDTH, SCREEN_HEIGHT, x, SCREEN_HEIGHT/2 - 4, line, COLOR_GREEN);

        // baterie + stav
        int batt = -1;
        char stat[64];
        read_battery(&batt, stat, sizeof(stat));

        if (batt >= 0) {
            snprintf(line, sizeof(line), "BAT %02d%% %s", batt, (stat[0] ? stat : ""));
        } else {
            snprintf(line, sizeof(line), "BAT --");
        }
        draw_text(screen_buf, SCREEN_WIDTH, SCREEN_HEIGHT, 8, SCREEN_HEIGHT - 18, line, COLOR_WHITE);

        // hlasitost
        snprintf(line, sizeof(line), "VOL %3d%%", g_volume);
        draw_text(screen_buf, SCREEN_WIDTH, SCREEN_HEIGHT,
                  SCREEN_WIDTH - 8 - (int)strlen(line)*8, SCREEN_HEIGHT - 18, line, COLOR_CYAN);

        // commit to framebuffer
        memcpy(fbp, screen_buf, fb_size);
*/
        usleep(AUDIO_USLEEP);
    }

    printf("[RADIO] STOP.\n");
    fflush(stdout);

    if (kbd>=0) close(kbd);
    if (dsp>=0) close(dsp);
    close(s);

    free(screen_buf);
    munmap(fbp, fb_size);
    close(fbfd);
}

