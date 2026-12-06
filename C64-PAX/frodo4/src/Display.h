// Display.h - PAX nahrada originalu (bez SDL). Verejne rozhrani zachovano,
// aby se jadro (VIC.cpp, C64.cpp) prelozilo beze zmen. Implementace v Display.cpp
// kresli primo do /dev/fb (320x200 vyrez z 384x272) a cte /dev/keypad.
#ifndef DISPLAY_H
#define DISPLAY_H
#include "Prefs.h"
#include <string>
#include <stdint.h>

constexpr unsigned DISPLAY_X = 0x180;   // 384
constexpr unsigned DISPLAY_Y = 0x110;   // 272

class C64;

class Display {
public:
    Display(C64 *c64);
    ~Display();

    void Pause();
    void Resume();
    void NewPrefs(const Prefs *prefs);
    void Update();

    void SetLEDs(int l0, int l1, int l2, int l3);
    void SetSpeedometer(int speed);
    void ShowNotification(std::string s);

    uint8_t *BitmapBase();
    int BitmapXMod();

    void PollKeyboard(uint8_t *key_matrix, uint8_t *rev_matrix, uint8_t *joystick);
    bool NumLock();

private:
    void init_colors();

    C64 *the_c64;
    uint8_t *vic_pixels;          // 384x272 8bit buffer, do nej kresli VIC
    uint16_t pal16[256];          // VIC barva -> RGB565
    int quit_requested;           // cerveny X
    // fb/keypad stav drzime v Display.cpp (staticky), ne tady
};

#endif
