// vt_audio.c - zvuk pro VideoTEST: MP2 (CT, libmad) a SBC (ESPFLIX), vystup OSS 32 kHz stereo
// Zvuk je hlavni hodiny: au_clock_us() = PTS prvniho zvukoveho ramce + kolik uz DSP opravdu prehral.
// Zapisuje se jen tolik, kolik se vejde (GETOSPACE) a drzi se ~0,35 s zasoby v DSP -> nic neblokuje.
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

static int g_type = AU_NONE, g_dsp = -1, g_dsp_total;    // g_dsp_total = velikost bufferu DSP v B
static uint8_t g_es[512 * 1024]; static int g_eslen;     // komprimovany vstup (ES); ESPFLIX kousek 384 KB nese ~70 KB SBC
static long long g_pts0 = -1;                  // PTS (us) prvniho ramce
static long long g_written;                    // snimku (32 kHz) zapsanych do DSP
static int g_hz;
static long long g_decoded_in;                 // vzorku na vstupni frekvenci (pro hodiny bez DSP)

// ---------------- DSP ----------------
static void dsp_open(void){
    if (g_dsp >= 0) return;
#ifdef VT_HOSTTEST
    g_dsp = -1; return;
#else
    g_dsp = open("/dev/snd/dsp", O_WRONLY | O_NONBLOCK);
    if (g_dsp < 0) g_dsp = open("/dev/dsp", O_WRONLY | O_NONBLOCK);
    if (g_dsp < 0) return;
    int frag = (16 << 16) | 12;                // 16 x 4 KB
    ioctl(g_dsp, SNDCTL_DSP_SETFRAGMENT, &frag);
    int fmt = AFMT_S16_LE, ch = 2, rate = DSP_RATE;
    ioctl(g_dsp, SNDCTL_DSP_SETFMT, &fmt);
    ioctl(g_dsp, SNDCTL_DSP_CHANNELS, &ch);
    ioctl(g_dsp, SNDCTL_DSP_SPEED, &rate);
    audio_buf_info bi; memset(&bi, 0, sizeof bi); ioctl(g_dsp, SNDCTL_DSP_GETOSPACE, &bi);
    g_dsp_total = bi.fragstotal * bi.fragsize;
    if (g_dsp_total <= 0) g_dsp_total = 65536;
#endif
}
static int dsp_free(void){                     // kolik B se vejde
    if (g_dsp < 0) return 1 << 20;
    audio_buf_info bi; if (ioctl(g_dsp, SNDCTL_DSP_GETOSPACE, &bi) < 0) return 0;
    return bi.bytes;
}
#ifdef VT_HOSTTEST
#include <sys/time.h>
static long long g_host_t0 = -1;              // na PC: DSP simulujeme hodinami
static long long host_us(void){ struct timeval tv; gettimeofday(&tv, NULL); return (long long)tv.tv_sec * 1000000LL + tv.tv_usec; }
#endif
static long long dsp_queued_frames(void){       // kolik snimku jeste ceka v DSP
#ifdef VT_HOSTTEST
    if (g_written == 0) return 0;
    if (g_host_t0 < 0) g_host_t0 = host_us();
    long long played = (host_us() - g_host_t0) * DSP_RATE / 1000000LL;
    if (played > g_written){ g_host_t0 += (played - g_written) * 1000000LL / DSP_RATE; played = g_written; }   // podteceni
    return g_written - played;
#endif
    if (g_dsp < 0) return 0;
    int f = dsp_free(); if (f > g_dsp_total) f = g_dsp_total;
    return (g_dsp_total - f) / 4;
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
    if (g_dsp >= 0){
        const uint8_t *p = (const uint8_t *)g_out; int left = o * 4;
        while (left > 0){
            int w = write(g_dsp, p, left);
            if (w < 0){ if (errno == EINTR) continue; break; }   // EAGAIN by nemel nastat - kontrolujeme misto predem
            p += w; left -= w;
        }
    }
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
    if (type != AU_NONE) dsp_open();
    if (g_dsp >= 0) ioctl(g_dsp, SNDCTL_DSP_RESET, 0);
}
void au_close(void){
    if (g_dsp >= 0){ ioctl(g_dsp, SNDCTL_DSP_RESET, 0); close(g_dsp); g_dsp = -1; }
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
        if (dsp_free() < 4096 * 2) break;                    // jeden ramec MP2 po prevzorkovani ~3,4 KB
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
int au_dsp_ok(void){ return g_dsp >= 0; }
