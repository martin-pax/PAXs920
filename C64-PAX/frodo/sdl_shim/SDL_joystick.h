#ifndef PAX_SDL_JOYSTICK_H
#define PAX_SDL_JOYSTICK_H
#include <stdint.h>
typedef struct SDL_Joystick SDL_Joystick;
typedef int32_t SDL_JoystickID;
static inline SDL_Joystick *SDL_JoystickOpen(int i){ (void)i; return 0; }
static inline void SDL_JoystickClose(SDL_Joystick *j){ (void)j; }
static inline int16_t SDL_JoystickGetAxis(SDL_Joystick *j, int a){ (void)j;(void)a; return 0; }
static inline uint8_t SDL_JoystickGetButton(SDL_Joystick *j, int b){ (void)j;(void)b; return 0; }
static inline SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick *j){ (void)j; return -1; }
#endif
