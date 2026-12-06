// -----------------------------------------------------------------------------
// PAX S920 – Internetové rádio – STEREO 32000 Hz (stable)
// 48k MP3 -> 32k stereo downsampling (cleanest for PAX audio HAL)
// STOP: '0' nebo '1'
// Hlasitost: '3' = +5 %, '9' = -5 % (0–200 %)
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

// radio stream
#define HOST "ic2.smcdn.pl"
#define PORT 80
#define PATH "/4070-1.mp3"

#define INBUF_SIZE   8192
#define DSP_RATE     32000     // ← STABILNÍ PRO PAX
#define DSP_CH       2         // stereo
#define AUDIO_USLEEP 1000

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

// globální hlasitost (0–200 %)
static int g_volume = 100;

// -----------------------------------------------------------------------------
// Aplikace hlasitosti na PCM buffer (interleaved stereo)
// -----------------------------------------------------------------------------
static void apply_volume(short *pcm, int frames, int channels)
{
    if (g_volume == 100) return;   // 1:1, nic neškálujeme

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

// ---------- open DSP ------------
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

// ---------- write fully ----------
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

// ---------- open keyboard ----------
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

// ---------- connect ----------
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

// ---------- skip headers ----------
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

    buf[hdr_end] = 0;
    printf("----- HEADER BEGIN -----\n%s\n----- HEADER END -----\n", buf);
    fflush(stdout);

    int remain = len - hdr_end;
    memmove(buf, buf+hdr_end, remain);
    *out_len = remain;
    return 0;
}

// ---------- 48k stereo -> 32k stereo ----------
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

// -----------------------------------------------------------------------------
// MAIN – _init()
// -----------------------------------------------------------------------------
void _init(void)
{
    printf("[RADIO] Start: STEREO 32000 Hz (0/1=STOP, 3=+hlas, 9=-hlas)\n");
    fflush(stdout);

    int s = connect_stream();
    if (s < 0) return;

    uint8_t buf[INBUF_SIZE];
    int buf_len;

    if (skip_headers(s, buf, &buf_len) < 0) {
        printf("[RADIO] Header fail\n");
        fflush(stdout);
        close(s);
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

    while (1) {
        if (handle_kbd(kbd)) break;

        if (buf_len < 1024) {
            int n = read(s, buf+buf_len, INBUF_SIZE-buf_len);
            if (n<=0) break;
            buf_len += n;
        }

        int samples = mp3dec_decode_frame(&dec, buf, buf_len, pcm, &fi);

        if (fi.frame_bytes == 0) continue;

        memmove(buf, buf+fi.frame_bytes, buf_len - fi.frame_bytes);
        buf_len -= fi.frame_bytes;

        if (samples <= 0) continue;

        if (dsp < 0) {
            dsp = open_dsp(DSP_RATE, DSP_CH);
            if (dsp < 0) break;
        }

        int out_samp = resample_48k_to_32k(pcm, samples, outbuf);

        // tady aplikujeme hlasitost na výstupní (32k stereo) buffer
        apply_volume(outbuf, out_samp, DSP_CH);

        int bytes = out_samp * 2 * sizeof(short);

        played += out_samp;

        write_all(dsp, outbuf, bytes);

        usleep(AUDIO_USLEEP);
    }

    printf("[RADIO] STOP.\n");
    fflush(stdout);

    if (kbd>=0) close(kbd);
    if (dsp>=0) close(dsp);
    close(s);
}

