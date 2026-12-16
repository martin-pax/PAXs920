// sord_core.h - C API jadra SORD M5 (sord_core.c)
#ifndef SORD_CORE_H
#define SORD_CORE_H
#include <stdint.h>
void sord_init(int sample_rate);
void sord_reset(void);
int  sord_load_cart(const char *path);      // NULL = vyjmout; 1 = OK
int  sord_cart_size(void);
void sord_frame(void);                      // 1/50 s
const uint8_t *sord_video(void);            // 256x192 indexu barev TMS (0..15)
int  sord_border(void);
void sord_keys(const uint8_t rows[7]);      // porty $30-$36, aktivni 1
void sord_joy(int v);                       // port $37
int  sord_audio(short *out, int n);         // n vzorku mono S16
int  sord_save_state(const char *path);
int  sord_load_state(const char *path);
#endif
