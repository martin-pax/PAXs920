// vt_audio.c - zvuk pro VideoTEST: MP2 (CT, libmad) a SBC (ESPFLIX), vystup OSS 32 kHz stereo
// Zvuk je hlavni hodiny: au_clock_us() = PTS prvniho zvukoveho ramce + kolik uz DSP opravdu prehral.
// Vystup jde pres sdileny kruhovy buffer do samostatneho procesu, ktery do DSP zapisuje blokujicim zpusobem.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <linux/soundcard.h>
#include "vt_audio.h"
#include "sbc_decoder.h"
#ifndef VT_NO_MAD
#include "fixed.h"
#include "stream.h"
#include "frame.h"
#include "synth.h"
#endif

#define DSP_RATE 32000
#define QUEUE_MS 350                          // kolik zvuku drzet v DSP dopredu
int au_volume = 80;                            // 0..100

static int g_type = AU_NONE;
static uint8_t g_es[512 * 1024]; static int g_eslen;     // komprimovany vstup (ES); ESPFLIX kousek 384 KB nese ~70 KB SBC
static long long g_pts0 = -1;                  // PTS (us) prvniho ramce
static long long g_written;                    // snimku (32 kHz) predanych k prehrani
static int g_hz;
static long long g_decoded_in;

// ---------------- vystup: samostatny proces s BLOKUJICIM zapisem do DSP (jako Winamp) ----------------
// Neblokujici /dev/dsp + GETOSPACE na PAXu nefunguje (v0.8: ticho, fronta stale "plna").
// Hlavni proces plni kruhovy buffer ve sdilene pameti, potomek z nej zapisuje do DSP.
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#define RING 32768                              // snimku (stereo) = ~1 s
#define DSP_FRAGS 4                             // 4 x 4 KB = 4096 snimku = 128 ms v ovladaci
#define DSP_LAT_FRAMES (DSP_FRAGS * 4096 / 4)
typedef struct {
    volatile uint32_t wpos;                     // zapsano rodicem (snimky)
    volatile uint32_t rpos;                     // predano do DSP potomkem
    volatile long long played;                  // odhad skutecne prehranych snimku
    volatile int alive, dsp_ok, err;
    volatile int underruns;                     // kolikrat zvuk dosel (ticho)
    volatile long long gap_frames;              // kolik snimku ticha celkem (odhad)
    int16_t buf[RING * 2];
} au_shm_t;
static au_shm_t *g_shm;
static pid_t g_apid = -1;
static void alog(const char *m){ int fd = open("/tmp/videotest.log", O_WRONLY | O_APPEND | O_CREAT, 0666); if (fd >= 0){ write(fd, m, strlen(m)); close(fd); } }

static void audio_child(void){
    int dsp = open("/dev/snd/dsp", O_WRONLY);
    if (dsp < 0) dsp = open("/dev/dsp", O_WRONLY);
    if (dsp < 0){ g_shm->err = errno; alog("AUDIO: /dev/dsp nejde otevrit\n"); _exit(1); }
    int frag = (DSP_FRAGS << 16) | 12;
    ioctl(dsp, SNDCTL_DSP_SETFRAGMENT, &frag);
    int fmt = AFMT_S16_LE, ch = 2, rate = DSP_RATE;
    ioctl(dsp, SNDCTL_DSP_SETFMT, &fmt);
    ioctl(dsp, SNDCTL_DSP_CHANNELS, &ch);
    ioctl(dsp, SNDCTL_DSP_SPEED, &rate);
    char m[160]; snprintf(m, sizeof m, "AUDIO: dsp fmt %d ch %d rate %d\n", fmt, ch, rate); alog(m);
    g_shm->dsp_ok = 1;
    long long total = 0; int idle = 0;
    for (;;){
        if (getppid() == 1) _exit(0);
        uint32_t w = g_shm->wpos, r = g_shm->rpos;
        uint32_t avail = w - r;
        if (avail == 0){
            if (++idle > 2){
                if (g_shm->played != total){ g_shm->played = total; g_shm->underruns++; }   // podteceni: ovladac dohral
                if (idle > 30) g_shm->gap_frames += DSP_RATE * 5 / 1000;                    // ticho po 5 ms (po ~128 ms dohrani)
            }
            usleep(5000); continue;
        }
        idle = 0;
        uint32_t n = avail > 1024 ? 1024 : avail;
        uint32_t i = r % RING; if (i + n > RING) n = RING - i;
        const uint8_t *p = (const uint8_t *)&g_shm->buf[i * 2]; int left = n * 4;
        while (left > 0){
            int k = write(dsp, p, left);
            if (k < 0){ if (errno == EINTR || errno == EAGAIN) { usleep(2000); continue; } g_shm->err = errno; break; }
            if (k == 0){ usleep(2000); continue; }
            p += k; left -= k;
        }
        g_shm->rpos = r + n;
        total += n;
        g_shm->played = total > DSP_LAT_FRAMES ? total - DSP_LAT_FRAMES : 0;
    }
}
static void audio_start(void){
#ifdef VT_HOSTTEST
    return;
#else
    if (g_apid > 0) return;
    if (!g_shm){
        g_shm = mmap(NULL, sizeof(au_shm_t), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (g_shm == MAP_FAILED){ g_shm = NULL; alog("AUDIO: mmap selhal\n"); return; }
    }
    g_shm->wpos = g_shm->rpos = 0; g_shm->played = 0; g_shm->dsp_ok = 0; g_shm->err = 0; g_shm->underruns = 0; g_shm->gap_frames = 0;
    pid_t p = fork();
    if (p == 0){ signal(SIGCHLD, SIG_DFL); audio_child(); _exit(0); }
    g_apid = p;
    char m[64]; snprintf(m, sizeof m, "AUDIO: proces %d\n", (int)p); alog(m);
#endif
}
static void audio_stop(void){
    if (g_apid > 0){ kill(g_apid, SIGKILL); usleep(20000); waitpid(g_apid, NULL, WNOHANG); g_apid = -1; }
    if (g_shm){ g_shm->wpos = g_shm->rpos = 0; g_shm->played = 0; }
}
#ifdef VT_HOSTTEST
#include <sys/time.h>
static long long g_host_t0 = -1;              // na PC: DSP simulujeme hodinami
static long long host_us(void){ struct timeval tv; gettimeofday(&tv, NULL); return (long long)tv.tv_sec * 1000000LL + tv.tv_usec; }
#endif
static long long played_frames(void){
#ifdef VT_HOSTTEST
    if (g_written == 0) return 0;
    if (g_host_t0 < 0) g_host_t0 = host_us();
    long long played = (host_us() - g_host_t0) * DSP_RATE / 1000000LL;
    if (played > g_written){ g_host_t0 += (played - g_written) * 1000000LL / DSP_RATE; played = g_written; }
    return played;
#else
    return g_shm ? g_shm->played : 0;
#endif
}
static long long dsp_queued_frames(void){ long long q = g_written - played_frames(); return q < 0 ? 0 : q; }
static int ring_free(void){
#ifdef VT_HOSTTEST
    return RING;
#else
    if (!g_shm) return 0;
    return RING - (int)(g_shm->wpos - g_shm->rpos);
#endif
}

// ---------------- prevzorkovani mono -> 32 kHz stereo (linearni 16.16) ----------------
static uint32_t g_rs_pos; static int16_t g_rs_last;
static int16_t g_out[8192];
static int resample(const int16_t *in, int n, int hz){
    uint32_t step = (uint32_t)(((uint64_t)hz << 16) / DSP_RATE);
    int o = 0, vol = au_volume * au_volume * 256 / 10000;
    while (o < 4096){
        int i = g_rs_pos >> 16; uint32_t fr = g_rs_pos & 0xFFFF;
        if (i >= n) break;
        int a = i ? in[i - 1] : g_rs_last, b = in[i];
        int v = ((a + (int)(((int64_t)(b - a) * fr) >> 16)) * vol) >> 8;
        g_out[o * 2] = g_out[o * 2 + 1] = (int16_t)v;
        o++; g_rs_pos += step;
    }
    g_rs_pos -= (uint32_t)n << 16;
    if (n > 0) g_rs_last = in[n - 1];
    return o;
}
static void out_pcm(const int16_t *pcm, int n, int hz){
    g_hz = hz; g_decoded_in += n;
    int o = resample(pcm, n, hz);
#ifndef VT_HOSTTEST
    if (g_shm){
        uint32_t w = g_shm->wpos;
        for (int i = 0; i < o; i++){ uint32_t k = (w + i) % RING; g_shm->buf[k * 2] = g_out[i * 2]; g_shm->buf[k * 2 + 1] = g_out[i * 2 + 1]; }
        g_shm->wpos = w + o;
    }
#endif
    g_written += o;
#ifdef VT_HOSTTEST
    static FILE *wf; if (!wf && getenv("VT_PCM")) wf = fopen(getenv("VT_PCM"), "wb");
    if (wf){ fwrite(g_out, 4, o, wf); fflush(wf); }
#endif
}

// ---------------- dekodery ----------------
static SBC_Decode g_sbc;
#ifndef VT_NO_MAD
static struct mad_stream g_ms; static struct mad_frame g_mf; static struct mad_synth g_msy; static int g_mad_on;
static inline int16_t mad_s16(mad_fixed_t v){
    v += 1L << (MAD_F_FRACBITS - 16);
    if (v >= MAD_F_ONE) v = MAD_F_ONE - 1; else if (v < -MAD_F_ONE) v = -MAD_F_ONE;
    return (int16_t)(v >> (MAD_F_FRACBITS + 1 - 16));
}
#endif
static void es_drop(int n){ if (n <= 0) return; if (n > g_eslen) n = g_eslen; memmove(g_es, g_es + n, g_eslen - n); g_eslen -= n; }

// dekoduje jeden ramec; 1 = ok, 0 = malo dat
static int decode_one(void){
    static int16_t pcm[1152 * 2];
    if (g_type == AU_SBC){
        int i = 0;
        while (i < g_eslen && g_es[i] != 0x9C) i++;            // synchronizace
        es_drop(i);
        if (g_eslen < 4) return 0;
        // delka ramce (mono/dual/stereo, 8 subpasem): 4 + 4*sb*ch/8 + ceil(blocks*bitpool*(ch? )/8)
        int h = g_es[1], blocks = 4 * (((h >> 4) & 3) + 1), mode = (h >> 2) & 3, sb = (h & 1) ? 8 : 4, bp = g_es[2];
        int ch = mode == 0 ? 1 : 2;
        int bits = (mode == 0 || mode == 1) ? blocks * ch * bp : (mode == 3 ? sb : 0) + blocks * bp;
        int flen = 4 + (4 * sb * ch) / 8 + (bits + 7) / 8;
        if (g_eslen < flen) return 0;
        int dec = 0;
        int used = sbc_decoder(&g_sbc, g_es, g_eslen, pcm, sizeof pcm, &dec);
        if (used <= 0){ es_drop(1); return 1; }
        int hz = (const int[]){ 16000, 32000, 44100, 48000 }[g_es[1] >> 6];
        int n = dec / 2;                                        // mono vzorky (u sterea bereme jen levy blok)
        if (g_sbc.channels > 1) n /= g_sbc.channels;
        out_pcm(pcm, n, hz);
        es_drop(used);
        return 1;
    }
#ifndef VT_NO_MAD
    if (g_type == AU_MP2){
        if (g_eslen < 8) return 0;
        mad_stream_buffer(&g_ms, g_es, g_eslen);
        for (;;){
            if (mad_frame_decode(&g_mf, &g_ms)){
                if (g_ms.error == MAD_ERROR_BUFLEN){ es_drop(g_ms.next_frame ? (int)(g_ms.next_frame - g_es) : 0); return 0; }
                if (MAD_RECOVERABLE(g_ms.error)) continue;
                es_drop(g_eslen); return 0;
            }
            mad_synth_frame(&g_msy, &g_mf);
            int n = g_msy.pcm.length; const mad_fixed_t *L = g_msy.pcm.samples[0];
            for (int i = 0; i < n; i++) pcm[i] = mad_s16(L[i]);
            out_pcm(pcm, n, g_msy.pcm.samplerate);
            es_drop((int)(g_ms.next_frame - g_es));
            return 1;
        }
    }
#endif
    return 0;
}

// ---------------- API ----------------
void au_reset(int type){
    g_type = type; g_eslen = 0; g_pts0 = -1; g_written = 0; g_decoded_in = 0; g_hz = 0;
#ifdef VT_HOSTTEST
    g_host_t0 = -1;
#endif
    g_rs_pos = 0; g_rs_last = 0;
    sbc_init(&g_sbc);
#ifndef VT_NO_MAD
    if (g_mad_on){ mad_synth_finish(&g_msy); mad_frame_finish(&g_mf); mad_stream_finish(&g_ms); }
    mad_stream_init(&g_ms); mad_frame_init(&g_mf); mad_synth_init(&g_msy); g_mad_on = 1;
#endif
    audio_stop();
    if (type != AU_NONE) audio_start();
}
void au_close(void){
    audio_stop();
    g_type = AU_NONE;
}
int au_type(void){ return g_type; }
void au_feed(const uint8_t *d, int n, long long pts_us){
    if (g_type == AU_NONE) return;
    if (pts_us >= 0 && g_pts0 < 0) g_pts0 = pts_us;
    if (n > (int)sizeof g_es - g_eslen) n = sizeof g_es - g_eslen;      // preteceni - zahodit (nemelo by)
    memcpy(g_es + g_eslen, d, n); g_eslen += n;
}
int au_es_len(void){ return g_eslen; }
// dekoduje a zapise, kolik se vejde; vraci 1 kdyz DSP neco hraje
int au_pump(void){
    if (g_type == AU_NONE) return 0;
    for (int guard = 0; guard < 16; guard++){
        long long q = dsp_queued_frames();
        if (q * 1000 / DSP_RATE >= QUEUE_MS) break;
        if (ring_free() < 4096) break;                       // jeden ramec MP2 po prevzorkovani ~840 snimku
        if (!decode_one()) break;
    }
    return g_written > 0;
}
// hodiny: PTS (us) toho, co prave zni; -1 = zvuk jeste nehraje
long long au_clock_us(void){
    if (g_type == AU_NONE || g_pts0 < 0 || g_written == 0) return -1;
    long long played = g_written - dsp_queued_frames();
    if (played < 0) played = 0;
    return g_pts0 + played * 1000000LL / DSP_RATE;
}
long long au_queued_ms(void){ return dsp_queued_frames() * 1000 / DSP_RATE; }
int au_hz(void){ return g_hz; }
int au_pid(void){ return (int)g_apid; }
int au_underruns(void){
#ifdef VT_HOSTTEST
    return 0;
#else
    return g_shm ? g_shm->underruns : 0;
#endif
}
long long au_gap_ms(void){
#ifdef VT_HOSTTEST
    return 0;
#else
    return g_shm ? g_shm->gap_frames * 1000 / DSP_RATE : 0;
#endif
}
long long au_played_ms(void){ return played_frames() * 1000 / DSP_RATE; }
int au_dsp_ok(void){
#ifdef VT_HOSTTEST
    return 1;
#else
    return g_shm && g_shm->dsp_ok;
#endif
}
