#ifndef PAX_SDL_SHIM_H
#define PAX_SDL_SHIM_H
#include "_sdlcommon.h"
#define SDL_DISABLE 0
static inline int  SDL_ShowCursor(int t){ (void)t; return 0; }
static inline void SDL_PumpEvents(void){}
typedef enum { SDL_FIRSTEVENT = 0, SDL_LASTEVENT = 0xFFFF } SDL_EventType_shim;
static inline void SDL_FlushEvents(Uint32 a, Uint32 b){ (void)a; (void)b; }
#include "SDL_joystick.h"
#include "SDL_gamecontroller.h"
#include "SDL_audio.h"
#endif
