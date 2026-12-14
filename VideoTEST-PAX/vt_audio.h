// vt_audio.h - zvuk pro VideoTEST (MP2 pres libmad, SBC), vystup OSS 32 kHz stereo
#ifndef VT_AUDIO_H
#define VT_AUDIO_H
#include <stdint.h>
enum { AU_NONE, AU_MP2, AU_SBC };
extern int au_volume;                                   // 0..100
void au_reset(int type);
void au_close(void);
int  au_type(void);
void au_feed(const uint8_t *d, int n, long long pts_us); // pts_us = -1 kdyz neni
int  au_es_len(void);
int  au_pump(void);                                     // dekodovat a zapsat, co se vejde
long long au_clock_us(void);                            // PTS (us) toho, co prave zni, -1 = nehraje
long long au_queued_ms(void);
int  au_hz(void);
int  au_dsp_ok(void);
int  au_pid(void);
int  au_underruns(void);                                // kolikrat dosel zvuk
long long au_gap_ms(void);                              // ticho celkem (ms)
long long au_played_ms(void);
#endif
