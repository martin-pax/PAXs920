#ifndef PAX_SDL_COMMON_H
#define PAX_SDL_COMMON_H
#include <stdint.h>
#include <string.h>
typedef uint8_t  Uint8;  typedef uint16_t Uint16; typedef uint32_t Uint32;
typedef int16_t  Sint16; typedef int32_t  Sint32;
#ifndef SDL_zero
#define SDL_zero(x) memset(&(x), 0, sizeof(x))
#endif
static inline const char *SDL_GetError(void){ return ""; }
static inline void SDL_free(void *p){ (void)p; }
#endif
