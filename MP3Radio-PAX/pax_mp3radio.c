// -----------------------------------------------------------------------------
// PAX S920 – Internetové rádio – STEREO 32000 Hz (fixed-point resampler, fast)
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

extern int usleep(unsigned int);

// stream
#define HOST "ic2.smcdn.pl"
#define PORT 80
#define PATH "/4070-1.mp3"

#define INBUF_SIZE   16384    // větší input buffer
#define DSP_RATE     32000
#define DSP_CH       2

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

// globální hlasitost (0..200)
static int g_volume = 100;

// aplikuj hlasitost (interleaved)
static inline void apply_volume(short *pcm, int frames, int channels)
{
    if (g_volume == 100) return;
    int total = frames * channels;
    int vol = g_volume;
    for (int i = 0; i < total; ++i) {
        int v = pcm[i];
        v = (v * vol) / 100;
        if (v > 32767) v = 32767;
        else if (v < -32768) v = -32768;
        pcm[i] = (short)v;
    }
}

// otevrit DSP
static int open_dsp(int rate, int ch)
{
    int fd = open("/dev/snd/dsp", O_WRONLY);
    if (fd < 0) fd = open("/dev/dsp", O_WRONLY);
    if (fd < 0) {
        fprintf(stderr, "[DSP] open fail: %s\n", strerror(errno));
        return -1;
    }

    int fmt = AFMT_S16_LE;
    ioctl(fd, SOUND_PCM_WRITE_BITS, &fmt);
    ioctl(fd, SOUND_PCM_WRITE_CHANNELS, &ch);
    int rr = rate;
    ioctl(fd, SOUND_PCM_WRITE_RATE, &rr);

    // tady jen jednou vypisujeme
    printf("[DSP] requested %d Hz, channels=%d, dsp rate=%d\n", rate, ch, rr);
    fflush(stdout);
    return fd;
}

// write_all
static void write_all(int fd, const void *buf, int len)
{
    const uint8_t *p = buf;
    while (len > 0) {
        int n = write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) { usleep(1000); continue; }
            fprintf(stderr, "[DSP] write err: %s\n", strerror(errno));
            return;
        }
        if (n == 0) { usleep(1000); continue; }
        len -= n;
        p += n;
    }
}

// klavesnice non-blocking
static int open_kbd(void)
{
    int fd = open("/dev/tty0", O_RDONLY | O_NONBLOCK);
    if (fd >= 0) printf("[KBD] 0/1 stop, 3/+vol, 9/-vol\n");
    else printf("[KBD] /dev/tty0 open fail\n");
    fflush(stdout);
    return fd;
}
static int handle_kbd(int fd)
{
    if (fd < 0) return 0;
    char c;
    int n = read(fd, &c, 1);
    if (n <= 0) return 0;
    if (c == '0' || c == '1') return 1;
    if (c == '3') { if (g_volume < 200) g_volume += 5; printf("[VOL] %d\n", g_volume); fflush(stdout); }
    if (c == '9') { if (g_volume > 0)   g_volume -= 5; printf("[VOL] %d\n", g_volume); fflush(stdout); }
    return 0;
}

// připojení
static int connect_stream(void)
{
    struct hostent *he = gethostbyname(HOST);
    if (!he) { fprintf(stderr, "[NET] DNS fail\n"); return -1; }
    unsigned char *ip = (unsigned char*)he->h_addr_list[0];
    printf("[NET] %s -> %d.%d.%d.%d\n", HOST, ip[0], ip[1], ip[2], ip[3]);

    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); return -1; }

    struct sockaddr_in addr;
    memset(&addr,0,sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(PORT);
    memcpy(&addr.sin_addr, ip, 4);

    if (connect(s, (struct sockaddr*)&addr, sizeof(addr)) < 0) { fprintf(stderr, "[NET] connect fail: %s\n", strerror(errno)); close(s); return -1; }

    char req[512];
    int len = snprintf(req, sizeof(req),
            "GET %s HTTP/1.0\r\n"
            "Host: %s\r\n"
            "User-Agent: PAX-RADIO\r\n"
            "Connection: close\r\n\r\n",
            PATH, HOST);
    write_all(s, req, len);
    printf("[NET] request sent\n");
    fflush(stdout);
    return s;
}

// skip headers (vrací v out_len zbytek dat)
static int skip_headers(int s, uint8_t *buf, int *out_len)
{
    int len = 0;
    int hdr_end = -1;
    while (1) {
        int n = read(s, buf + len, INBUF_SIZE - len);
        if (n <= 0) return -1;
        len += n;
        for (int i = 0; i + 3 < len; ++i) {
            if (buf[i] == '\r' && buf[i+1] == '\n' && buf[i+2] == '\r' && buf[i+3] == '\n') {
                hdr_end = i + 4; break;
            }
        }
        if (hdr_end >= 0) break;
    }
    // tisk hlaviček jednou
    buf[hdr_end] = 0;
    printf("----- HEADER -----\n%s\n------------------\n", buf);
    int remain = len - hdr_end;
    if (remain > 0) memmove(buf, buf + hdr_end, remain);
    *out_len = remain;
    return 0;
}

// -----------------------------------------------------------------------------
// Fixed-point resampler: in_rate -> DSP_RATE (32000), interleaved stereo
// - používá 64-bit akumulátor, 16-bit frakce (rychlé, žádné float op)
// in_frames = počet vstupních frames (samples per channel)
// ch = počet kanálů (1/2)
// out = buffer interleaved, vrací počet výstupních frames
// -----------------------------------------------------------------------------
static int resample_to_32k_fixed(const short *in, int in_frames, int in_rate, int ch, short *out)
{
    if (in_frames <= 0) return 0;
    if (ch <= 0) ch = 1;

    // step = (in_rate / DSP_RATE) in 32.32 fixed-point (we step source per output)
    uint64_t step = ((uint64_t)in_rate << 32) / (uint64_t)DSP_RATE;
    uint64_t pos  = 0; // 32.32 fixed point
    // odhad výstupních frames (bez alokace)
    int out_max = (int)(( (uint64_t)in_frames << 32 ) / step) + 2;
    if (out_max <= 0) return 0;

    int of = 0;
    while (1) {
        uint64_t idx64 = pos >> 32;
        if (idx64 >= (uint64_t)in_frames) break;
        int i = (int)idx64;
        uint32_t frac32 = (uint32_t)(pos & 0xFFFFFFFFu);
        // zmenšíme na 16-bit frakci pro rychlou interpolaci
        uint32_t frac16 = frac32 >> 16; // 0..65535

        // pokud i+1 mimo, použij i (bez interpolace)
        int i1 = (i + 1 < in_frames) ? (i + 1) : i;

        for (int c = 0; c < ch; ++c) {
            int s0 = in[i*ch + c];
            int s1 = in[i1*ch + c];
            int diff = s1 - s0;
            // interpolace: s0 + (diff * frac16) >> 16
            int val = s0 + ((diff * (int)frac16) >> 16);
            if (val > 32767) val = 32767;
            else if (val < -32768) val = -32768;
            out[of*ch + c] = (short)val;
        }

        of++;
        pos += step;
    }

    return of;
}

// -----------------------------------------------------------------------------
// MAIN
// -----------------------------------------------------------------------------
void _init(void)
{
    printf("[RADIO] start stereo 32k (fixed-point)\n");
    fflush(stdout);

    int s = connect_stream();
    if (s < 0) return;

    static uint8_t buf[INBUF_SIZE];
    int buf_len = 0;
    if (skip_headers(s, buf, &buf_len) < 0) { fprintf(stderr, "[NET] header fail\n"); close(s); return; }

    int kbd = open_kbd();

    mp3dec_t dec;
    mp3dec_init(&dec);

    // minimp3 vrací max MINIMP3_MAX_SAMPLES_PER_FRAME *channels? 
    // buffer velikost: MINIMP3_MAX_SAMPLES_PER_FRAME je samples per channel (cca 1152)
    short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME * 2];   // alokuj s rezervou pro stereo
    short outbuf[MINIMP3_MAX_SAMPLES_PER_FRAME * 2]; // výstupní buffer

    mp3dec_frame_info_t fi;
    int dsp = -1;

    while (1) {
        if (handle_kbd(kbd)) break;

        if (buf_len < 2048) {
            int n = read(s, buf + buf_len, INBUF_SIZE - buf_len);
            if (n <= 0) break;
            buf_len += n;
        }

        int samples = mp3dec_decode_frame(&dec, buf, buf_len, pcm, &fi);
        if (fi.frame_bytes == 0) continue;

        // posun zbývajících dat
        if (fi.frame_bytes < buf_len) {
            memmove(buf, buf + fi.frame_bytes, buf_len - fi.frame_bytes);
            buf_len -= fi.frame_bytes;
        } else {
            buf_len = 0;
        }

        if (samples <= 0) continue;

        // samples = počet vzorků na kanál (frames)
        if (dsp < 0) {
            dsp = open_dsp(DSP_RATE, DSP_CH);
            if (dsp < 0) break;
        }

        // resample (fixed-point), použij skutečné fi.hz a fi.channels
        int out_frames = resample_to_32k_fixed(pcm, samples, fi.hz, fi.channels, outbuf);

        // aplikuj hlasitost (channels = fi.channels)
        apply_volume(outbuf, out_frames, fi.channels);

        int bytes = out_frames * fi.channels * (int)sizeof(short);
        if (bytes > 0) write_all(dsp, outbuf, bytes);

        // žádné usleep / velmi malé; necháme kernel a DSP plynout
        // usleep(1000);
    }

    printf("[RADIO] stop\n");
    if (kbd >= 0) close(kbd);
    if (dsp >= 0) close(dsp);
    close(s);
}

