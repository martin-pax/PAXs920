#ifndef PAX_SDL_AUDIO_H
#include "_sdlcommon.h"
#define PAX_SDL_AUDIO_H
#include <stdint.h>
#define AUDIO_S16SYS 0x8010
#define SDL_AUDIO_ALLOW_FREQUENCY_CHANGE 0x01
#define SDL_AUDIO_ALLOW_SAMPLES_CHANGE   0x08
typedef uint32_t SDL_AudioDeviceID;
typedef void (*SDL_AudioCallback)(void *userdata, uint8_t *stream, int len);
typedef struct {
    int freq; uint16_t format; uint8_t channels; uint8_t silence;
    uint16_t samples; uint16_t padding; uint32_t size;
    SDL_AudioCallback callback; void *userdata;
} SDL_AudioSpec;
// stub: "otevre" audio -> vrati 0 (neuspech), ale vyplni obtained rozumnou freq,
// aby SID.cpp nedelil nulou (pouziva obtained.freq v nekolika vzorcich).
static inline SDL_AudioDeviceID SDL_OpenAudioDevice(const char *dev, int capture,
        const SDL_AudioSpec *desired, SDL_AudioSpec *obtained, int allowed){
    (void)dev;(void)capture;(void)allowed;
    if (obtained){ *obtained = *desired; if (obtained->freq <= 0) obtained->freq = 44100; }
    return 0;  // 0 = neuspech -> SID nezapne vystup, ale freq je platna
}
static inline void SDL_CloseAudioDevice(SDL_AudioDeviceID d){ (void)d; }
static inline void SDL_PauseAudioDevice(SDL_AudioDeviceID d, int pause){ (void)d;(void)pause; }
#endif
