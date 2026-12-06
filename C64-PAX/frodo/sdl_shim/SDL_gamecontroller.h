#ifndef PAX_SDL_GAMECONTROLLER_H
#define PAX_SDL_GAMECONTROLLER_H
#include <stdint.h>
#include "SDL_joystick.h"
typedef struct SDL_GameController SDL_GameController;
typedef enum {
    SDL_CONTROLLER_BUTTON_INVALID = -1,
    SDL_CONTROLLER_BUTTON_A = 0,
    SDL_CONTROLLER_BUTTON_DPAD_UP = 11,
    SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    SDL_CONTROLLER_BUTTON_DPAD_LEFT,
    SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    SDL_CONTROLLER_BUTTON_MAX
} SDL_GameControllerButton;
typedef enum {
    SDL_CONTROLLER_AXIS_INVALID = -1,
    SDL_CONTROLLER_AXIS_LEFTX = 0, SDL_CONTROLLER_AXIS_LEFTY,
    SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY,
    SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT
} SDL_GameControllerAxis;
static inline int  SDL_IsGameController(int i){ (void)i; return 0; }
static inline SDL_GameController *SDL_GameControllerOpen(int i){ (void)i; return 0; }
static inline void SDL_GameControllerClose(SDL_GameController *c){ (void)c; }
static inline int16_t SDL_GameControllerGetAxis(SDL_GameController *c, SDL_GameControllerAxis a){ (void)c;(void)a; return 0; }
static inline uint8_t SDL_GameControllerGetButton(SDL_GameController *c, SDL_GameControllerButton b){ (void)c;(void)b; return 0; }
static inline int SDL_GameControllerRumble(SDL_GameController *c, uint16_t a, uint16_t b, uint32_t d){ (void)c;(void)a;(void)b;(void)d; return 0; }
static inline SDL_GameControllerButton SDL_GameControllerGetButtonFromString(const char *s){ (void)s; return SDL_CONTROLLER_BUTTON_INVALID; }
static inline const char *SDL_GameControllerGetStringForButton(SDL_GameControllerButton b){ (void)b; return ""; }
#endif
