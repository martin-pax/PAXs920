#include "audio.h"
#include "ui.h"     // Pro volání zobraz_info
#include "kbd.h"    // Pro kbd_read_char
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <linux/soundcard.h>
#include <sys/ioctl.h>
#include <sys/mman.h> // Pro usleep

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

// Externí deklarace usleep (z tvého původního kódu)
extern int usleep(unsigned int);

// Implementace DSP funkcí
static int open_dsp(int rate, int ch)
{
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

static void write_all(int fd, const void *buf, int len)
{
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

static int resample_48k_to_32k(const short *in, int samples, short *out)
{
    double step = 48000.0 / 32000.0;
    double pos = 0.0;
    int out_n = 0;

    while ((int)pos < samples) {
        int i = (int)pos;
        out[out_n*2+0] = in[i*2+0];
        out[out_n*2+1] = in[i*2+1];
        out_n++;
        pos += step;
    }
    return out_n;
}

static void apply_volume(short *buf, int frames, int channels)
{
    int total = frames * channels;
    int v = g_volume_percent;
    for (int i = 0; i < total; i++) {
        int s = buf[i];
        s = (s * v) / 100;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        buf[i] = (short)s;
    }
}

// Implementace síťových funkcí
int connect_stream(void)
{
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
    if (s < 0) {
        printf("[NET] socket FAIL: %s\n", strerror(errno));
        return -1;
    }

    struct sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(PORT);
    memcpy(&addr.sin_addr, ip, 4);

    if (connect(s, (void*)&addr, sizeof(addr)) < 0) {
        printf("[NET] connect FAIL: %s\n", strerror(errno));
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

static int skip_headers(int s, uint8_t *buf, int *out_len)
{
    int len = 0;
    int hdr_end = -1;
    while (1) {
        int n = read(s, buf + len, INBUF_SIZE - len);
        if (n <= 0) return -1;
        len += n;
        for (int i = 0; i + 3 < len; i++) {
            if (buf[i]=='\r' && buf[i+1]=='\n' &&
                buf[i+2]=='\r' && buf[i+3]=='\n') {
                hdr_end = i + 4;
                break;
            }
        }
        if (hdr_end >= 0) break;
    }
    buf[hdr_end] = 0;
    printf("----- HEADER BEGIN -----\n%s\n----- HEADER END -----\n", buf);
    fflush(stdout);
    int remain = len - hdr_end;
    memmove(buf, buf + hdr_end, remain);
    *out_len = remain;
    return 0;
}


// IMPLEMENTACE HLAVNÍ SMYČKY (run_radio)
int run_radio(void)
{
    g_socket_fd = connect_stream();
    if (g_socket_fd < 0) return -1;

    uint8_t buf[INBUF_SIZE];
    int buf_len = 0;

    if (skip_headers(g_socket_fd, buf, &buf_len) < 0) {
        printf("[RADIO] Header fail\n");
        fflush(stdout);
        close(g_socket_fd); g_socket_fd = -1;
        return -1;
    }

    mp3dec_t dec;
    mp3dec_init(&dec);

    short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    short outbuf[MINIMP3_MAX_SAMPLES_PER_FRAME];
    mp3dec_frame_info_t fi;

    g_dsp_fd = -1;
    long long played = 0;

    time_t last_ui_sec = 0;
    time_t now;

    printf("[RADIO] Dekoduji...\n");
    fflush(stdout);

    while (1) {
        // --- Klávesnice ---
        char key;
        if (kbd_read_char(g_tty_fd, &key) == 1) {
            printf("[KBD] '%c' (%d)\n", (key >= 32 && key < 127)?key:'.', (int)(unsigned char)key);
            fflush(stdout);

            if (key == '0' || key == '1') {
                printf("[RADIO] STOP key.\n");
                fflush(stdout);
                break;
            } else if (key == '9') {
                if (g_volume_percent < 150) g_volume_percent += 5;
                printf("[VOL] %d%%\n", g_volume_percent);
                fflush(stdout);
                zobraz_info(1.0f);
            } else if (key == '8') {
                if (g_volume_percent > 0) g_volume_percent -= 5;
                printf("[VOL] %d%%\n", g_volume_percent);
                fflush(stdout);
                zobraz_info(1.0f);
            }
        }

        // --- UI refresh 1× za sekundu ---
        now = time(NULL);
        if (g_fbp && g_ui_buffer && now != last_ui_sec) {
            last_ui_sec = now;
            zobraz_info(1.0f);
        }

        // dotáhnout data ze sítě
        if (buf_len < 1024) {
            int n = read(g_socket_fd, buf + buf_len, INBUF_SIZE - buf_len);
            if (n <= 0) {
                printf("[NET] EOF/ERR, konec.\n");
                fflush(stdout);
                break;
            }
            buf_len += n;
        }

        // dekódování
        int samples = mp3dec_decode_frame(&dec, buf, buf_len, pcm, &fi);
        if (fi.frame_bytes == 0) continue;

        memmove(buf, buf + fi.frame_bytes, buf_len - fi.frame_bytes);
        buf_len -= fi.frame_bytes;

        if (samples <= 0) continue;

        if (g_dsp_fd < 0) {
            g_dsp_fd = open_dsp(DSP_RATE, DSP_CH);
            if (g_dsp_fd < 0) break;
        }

        int out_samp = resample_48k_to_32k(pcm, samples, outbuf);
        int bytes = out_samp * 2 * sizeof(short);

        apply_volume(outbuf, out_samp, DSP_CH);
        write_all(g_dsp_fd, outbuf, bytes);

        usleep(AUDIO_USLEEP);
    }

    printf("[RADIO] Hlavní smyčka STOP.\n");
    fflush(stdout);
    if (g_dsp_fd >= 0) { close(g_dsp_fd); g_dsp_fd = -1; }
    if (g_socket_fd >= 0) { close(g_socket_fd); g_socket_fd = -1; }
    return 0;
}
