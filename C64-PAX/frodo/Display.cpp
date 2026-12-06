// Display.cpp - PAX nahrada Frodo SDL displeje. Kresli primo do /dev/fb
// (320x200 vyrez z VIC 384x272 na stred 320x240, RGB565, otoceno 180° jako genesis),
// vstup z /dev/keypad -> C64 joystick (port 2). Zadne SDL.
#include "sysdeps.h"
#include "Display.h"
#include "C64.h"
#include "Prefs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <linux/input.h>
#include <linux/kd.h>      // KDKBDREP (rychlejsi key-repeat pro tty0-matice)

// --- displej ---
#define SCREEN_W 320
#define SCREEN_H 240
#ifndef FB_PATH
#define FB_PATH "/dev/fb"
#endif
#define KEYPAD_PATH "/dev/keypad"

// VIC kresli 384x272 (DISPLAY_X x DISPLAY_Y); C64 cista plocha 320x200 je na stred.
// Offset doladime podle hosttest screenshotu.
#ifndef FCROP_X
#define FCROP_X 32
#endif
#ifndef FCROP_Y
#define FCROP_Y 36
#endif
#define C64W 320
#define C64H 200

// scankody PAX keypadu (z genesis.c)
#define SC_2 3
#define SC_4 5
#define SC_6 7
#define SC_8 9
#define SC_1 2
#define SC_0 11
#define SC_ENTER 28
#define SC_ESC 223        // cerveny X -> konec

// pepto paleta C64 (16 barev, stejna jako chips m6569)
static const uint8_t PEPTO[16][3] = {
    {0x00,0x00,0x00},{0xff,0xff,0xff},{0x81,0x33,0x38},{0x75,0xce,0xc8},
    {0x8e,0x3c,0x97},{0x56,0xac,0x4d},{0x2e,0x2c,0x9b},{0xed,0xf1,0x71},
    {0x8e,0x50,0x29},{0x55,0x38,0x00},{0xc4,0x6c,0x71},{0x4a,0x4a,0x4a},
    {0x7b,0x7b,0x7b},{0xa9,0xff,0x9f},{0x70,0x6d,0xeb},{0xb2,0xb2,0xb2},
};

static inline uint16_t rgb565(int r,int g,int b){
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// ---- OTG USB klavesnice -> C64 matice ----
// MATRIX(row,col) = (row<<3)|col; |0x80 = se shiftem, |0x40 = joystick (nepouzito tady).
#define MATRIX(a,b) (((a) << 3) | (b))
// Linux evdev KEY_* -> c64_key (MATRIX), -1 = nic. (hodnoty prevzaty z Frodo Display.cpp)
static int linux_to_c64(int code){
    switch (code){
        case KEY_A: return MATRIX(1,2); case KEY_B: return MATRIX(3,4);
        case KEY_C: return MATRIX(2,4); case KEY_D: return MATRIX(2,2);
        case KEY_E: return MATRIX(1,6); case KEY_F: return MATRIX(2,5);
        case KEY_G: return MATRIX(3,2); case KEY_H: return MATRIX(3,5);
        case KEY_I: return MATRIX(4,1); case KEY_J: return MATRIX(4,2);
        case KEY_K: return MATRIX(4,5); case KEY_L: return MATRIX(5,2);
        case KEY_M: return MATRIX(4,4); case KEY_N: return MATRIX(4,7);
        case KEY_O: return MATRIX(4,6); case KEY_P: return MATRIX(5,1);
        case KEY_Q: return MATRIX(7,6); case KEY_R: return MATRIX(2,1);
        case KEY_S: return MATRIX(1,5); case KEY_T: return MATRIX(2,6);
        case KEY_U: return MATRIX(3,6); case KEY_V: return MATRIX(3,7);
        case KEY_W: return MATRIX(1,1); case KEY_X: return MATRIX(2,7);
        case KEY_Y: return MATRIX(3,1); case KEY_Z: return MATRIX(1,4);
        case KEY_1: return MATRIX(7,0); case KEY_2: return MATRIX(7,3);
        case KEY_3: return MATRIX(1,0); case KEY_4: return MATRIX(1,3);
        case KEY_5: return MATRIX(2,0); case KEY_6: return MATRIX(2,3);
        case KEY_7: return MATRIX(3,0); case KEY_8: return MATRIX(3,3);
        case KEY_9: return MATRIX(4,0); case KEY_0: return MATRIX(4,3);
        case KEY_SPACE: return MATRIX(7,4);
        case KEY_ENTER: case KEY_KPENTER: return MATRIX(0,1);
        case KEY_BACKSPACE: case KEY_DELETE: return MATRIX(0,0);
        case KEY_INSERT: return MATRIX(0,0) | 0x80;
        case KEY_ESC: return MATRIX(7,7);                    // RUN/STOP
        case KEY_HOME: return MATRIX(6,3);                   // CLR/HOME
        case KEY_LEFTSHIFT: return MATRIX(1,7);
        case KEY_RIGHTSHIFT: return MATRIX(6,4);
        case KEY_LEFTCTRL: case KEY_TAB: case KEY_RIGHTCTRL: return MATRIX(7,2);
        case KEY_LEFTALT: case KEY_RIGHTALT: return MATRIX(7,5);   // C=
        case KEY_UP:    return MATRIX(0,7) | 0x80;
        case KEY_DOWN:  return MATRIX(0,7);
        case KEY_LEFT:  return MATRIX(0,2) | 0x80;
        case KEY_RIGHT: return MATRIX(0,2);
        case KEY_COMMA: return MATRIX(5,7); case KEY_DOT: return MATRIX(5,4);
        case KEY_MINUS: return MATRIX(5,0); case KEY_EQUAL: return MATRIX(5,3);
        case KEY_SEMICOLON: return MATRIX(5,5); case KEY_APOSTROPHE: return MATRIX(6,2);
        case KEY_SLASH: return MATRIX(6,7); case KEY_LEFTBRACE: return MATRIX(5,6);
        case KEY_RIGHTBRACE: return MATRIX(6,1); case KEY_GRAVE: return MATRIX(7,1);
        case KEY_BACKSLASH: return MATRIX(6,6);
        case KEY_F1: return MATRIX(0,4); case KEY_F3: return MATRIX(0,5);
        case KEY_F5: return MATRIX(0,6); case KEY_F7: return MATRIX(0,3);
        default: return -1;
    }
}
// aplikuj c64_key (stisk/uvolneni) na matici - stejne jako Frodo
static void apply_c64_key(uint8_t *km, uint8_t *rm, int c64_key, int key_up){
    int shifted = c64_key & 0x80;
    int byte = (c64_key >> 3) & 7;
    int bit  = c64_key & 7;
    if (key_up){
        if (shifted){ km[6] |= 0x10; rm[4] |= 0x40; }
        km[byte] |= (1 << bit);  rm[bit] |= (1 << byte);
    } else {
        if (shifted){ km[6] &= 0xef; rm[4] &= 0xbf; }
        km[byte] &= ~(1 << bit);  rm[bit] &= ~(1 << byte);
    }
}
// ASCII -> PETSCII pro vlozeni do klavesnicoveho bufferu C64 ($0277, pocet $C6).
// To je "terminalove" chovani (jako Frodo autostart "RUN\r") - zadne casovani matice.
static int ascii_to_petscii(unsigned char c){
    if (c >= 'a' && c <= 'z') return c - 0x20;   // male -> velke ($41-$5A)
    if (c >= 0x20 && c <= 0x3F) return c;        // ' ' ! " # $..9 : ; < = > ?  (ASCII==PETSCII)
    if (c >= 'A' && c <= 'Z') return c;          // $41-$5A
    if (c == '\r' || c == '\n') return 0x0D;     // RETURN
    if (c == 0x7f || c == 0x08) return 0x14;     // DEL/INST
    if (c == '@') return 0x40; if (c == '[') return 0x5B;
    if (c == ']') return 0x5D;
    return 0;                                    // ostatni ignoruj
}

// (stare matrix mapovani ponechano nepouzite)
static int ascii_to_c64(unsigned char c){
    if (c >= 'a' && c <= 'z') c -= 32;                 // na velke
    switch (c){
        case 'A': return MATRIX(1,2); case 'B': return MATRIX(3,4);
        case 'C': return MATRIX(2,4); case 'D': return MATRIX(2,2);
        case 'E': return MATRIX(1,6); case 'F': return MATRIX(2,5);
        case 'G': return MATRIX(3,2); case 'H': return MATRIX(3,5);
        case 'I': return MATRIX(4,1); case 'J': return MATRIX(4,2);
        case 'K': return MATRIX(4,5); case 'L': return MATRIX(5,2);
        case 'M': return MATRIX(4,4); case 'N': return MATRIX(4,7);
        case 'O': return MATRIX(4,6); case 'P': return MATRIX(5,1);
        case 'Q': return MATRIX(7,6); case 'R': return MATRIX(2,1);
        case 'S': return MATRIX(1,5); case 'T': return MATRIX(2,6);
        case 'U': return MATRIX(3,6); case 'V': return MATRIX(3,7);
        case 'W': return MATRIX(1,1); case 'X': return MATRIX(2,7);
        case 'Y': return MATRIX(3,1); case 'Z': return MATRIX(1,4);
        case '1': return MATRIX(7,0); case '2': return MATRIX(7,3);
        case '3': return MATRIX(1,0); case '4': return MATRIX(1,3);
        case '5': return MATRIX(2,0); case '6': return MATRIX(2,3);
        case '7': return MATRIX(3,0); case '8': return MATRIX(3,3);
        case '9': return MATRIX(4,0); case '0': return MATRIX(4,3);
        case ' ': return MATRIX(7,4);
        case '\r': case '\n': return MATRIX(0,1);      // RETURN
        case 0x7f: case 0x08: return MATRIX(0,0);      // DEL
        case ',': return MATRIX(5,7); case '.': return MATRIX(5,4);
        case '/': return MATRIX(6,7); case ':': return MATRIX(5,5);
        case ';': return MATRIX(6,2); case '=': return MATRIX(6,5);
        case '+': return MATRIX(5,0); case '-': return MATRIX(5,3);
        case '*': return MATRIX(6,1); case '@': return MATRIX(5,6);
        // shiftovane symboly (shift + zaklad)
        case '!': return MATRIX(7,0)|0x80; case '"': return MATRIX(7,3)|0x80;
        case '#': return MATRIX(1,0)|0x80; case '$': return MATRIX(1,3)|0x80;
        case '%': return MATRIX(2,0)|0x80; case '&': return MATRIX(2,3)|0x80;
        case '\'':return MATRIX(3,0)|0x80; case '(': return MATRIX(3,3)|0x80;
        case ')': return MATRIX(4,0)|0x80; case '?': return MATRIX(6,7)|0x80;
        case '<': return MATRIX(5,7)|0x80; case '>': return MATRIX(5,4)|0x80;
        default: return -1;
    }
}

// fb + keypad stav (staticky, drzen mimo tridu)
static int      s_fb_fd = -1, s_kbd_fd = -1;
static uint16_t *s_fb = nullptr;
static uint16_t s_frame[SCREEN_W * SCREEN_H];
static uint8_t  s_joy = 0xFF;      // C64 joystick active-low (0 = stisk)
static int      s_quit = 0;
static int      s_evdev_fd = -1;   // klavesnice evdev /dev/input/eventN (down/up -> matice)
static int      s_tty0_fd = -1;    // klavesnice /dev/tty0 (ASCII -> buffer, pro psani)
static int      s_kbd_tried = 0;   // uz jsme zkusili otevrit klavesnice
static int      s_mx_init = 0;     // matice jednou vynulovana na 0xFF
// rezim klavesnice (nastavuje menu ve frontend.cpp): 0 = PSANI (tty0 buffer),
// 1 = HRA (matice). Default psani (overene funguje pro BASIC).
int g_c64_kbd_matrix = 0;
// HRA pres tty0: drzeni klavesy (tty0 nedava key-up) - uvolni az po pauze.
// Kernel key-repeat zrychlime (KDKBDREP), takze drzena klavesa se stale obnovuje.
#define HOLD_MAX 12
#define HOLD_FRAMES 7      // ~140 ms (prekleni repeat delay)
static struct { int key; int ttl; } s_hold[HOLD_MAX];

#ifdef FRODO_HOSTTEST
static int s_frames = 0;
static void dump_ppm_and_quit(C64 *c64);
#endif

Display::Display(C64 *c64)
{
    the_c64 = c64;
    quit_requested = 0;
    vic_pixels = (uint8_t*)malloc(DISPLAY_X * DISPLAY_Y);
    if (vic_pixels) memset(vic_pixels, 0, DISPLAY_X * DISPLAY_Y);
    init_colors();

#ifdef FRODO_HOSTTEST
    s_fb_fd = open(FB_PATH, O_RDWR | O_CREAT, 0666);
    if (s_fb_fd >= 0) ftruncate(s_fb_fd, (off_t)SCREEN_W*SCREEN_H*2);
#else
    s_fb_fd = open(FB_PATH, O_RDWR);
#endif
    if (s_fb_fd >= 0)
        s_fb = (uint16_t*)mmap(0, (size_t)SCREEN_W*SCREEN_H*2, PROT_READ|PROT_WRITE, MAP_SHARED, s_fb_fd, 0);
    if (s_fb == MAP_FAILED) s_fb = nullptr;

#ifndef FRODO_HOSTTEST
    s_kbd_fd = open(KEYPAD_PATH, O_RDWR | O_NONBLOCK);
#endif
    printf("[FRODO] Display: fb=%s kbd=%s\n", s_fb ? "ok" : "NE", s_kbd_fd>=0 ? "ok" : "ne");
    fflush(stdout);
}

Display::~Display()
{
    if (s_fb) munmap(s_fb, (size_t)SCREEN_W*SCREEN_H*2);
    if (s_fb_fd >= 0) close(s_fb_fd);
    if (s_kbd_fd >= 0) close(s_kbd_fd);
    if (vic_pixels) free(vic_pixels);
}

void Display::init_colors()
{
    for (int i = 0; i < 256; i++){
        int j = i & 0x0F;
        pal16[i] = rgb565(PEPTO[j][0], PEPTO[j][1], PEPTO[j][2]);
    }
}

uint8_t *Display::BitmapBase() { return vic_pixels; }
int      Display::BitmapXMod() { return DISPLAY_X; }

// prevod VIC 384x272 (8bit) -> vyrez 320x200 -> stred 320x240 -> otoceni 180° -> fb
void Display::Update()
{
    if (vic_pixels){
        memset(s_frame, 0, sizeof(s_frame));
        const int yoff = (SCREEN_H - C64H) / 2;   // 20
        for (int y = 0; y < C64H; y++){
            const uint8_t *src = vic_pixels + (FCROP_Y + y) * DISPLAY_X + FCROP_X;
            uint16_t *d = s_frame + (yoff + y) * SCREEN_W;
            for (int x = 0; x < C64W; x++) d[x] = pal16[src[x]];
        }
        if (s_fb){
            for (int i = 0; i < SCREEN_W*SCREEN_H; i++)
                s_fb[i] = s_frame[(SCREEN_W*SCREEN_H - 1) - i];   // 180°
        }
    }
#ifdef FRODO_HOSTTEST
    if (++s_frames >= FRODO_HOSTTEST) dump_ppm_and_quit(the_c64);
#else
    // [PERF] mereni: cas mezi snimky (Frodo si paci na 50 Hz; ~20 ms = plna
    // rychlost, vic = nestiha). Prumer za 50 snimku.
    static struct timeval prev; static int nf = 0; static long acc = 0;
    struct timeval now; gettimeofday(&now, 0);
    if (nf > 0) acc += (now.tv_sec-prev.tv_sec)*1000000L + (now.tv_usec-prev.tv_usec);
    prev = now;
    if (++nf >= 51){
        long avg = acc / (nf-1);
        printf("[PERF] %ld.%ld ms/snimek  ~%ld fps  (cil 20 ms/50 fps)%s\n",
               avg/1000, (avg%1000)/100, 1000000/(avg>0?avg:1),
               avg <= 22000 ? " PLNA RYCHLOST" : " nestiha");
        fflush(stdout);
        nf = 1; acc = 0;
    }
#endif
}

void Display::PollKeyboard(uint8_t *key_matrix, uint8_t *rev_matrix, uint8_t *joystick)
{
    // matici inicializuj jednou na 0xFF (nestisknuto); dal aplikujeme inkrementalne
    if (!s_mx_init){ memset(key_matrix, 0xFF, 8); memset(rev_matrix, 0xFF, 8); s_mx_init = 1; }

#ifndef FRODO_HOSTTEST
    // 1) PAX keypad -> C64 joystick (port 2), cerveny X = konec
    if (s_kbd_fd >= 0){
        struct input_event ev;
        while (read(s_kbd_fd, &ev, sizeof(ev)) == (int)sizeof(ev)){
            if (ev.type != EV_KEY || ev.value < 0 || ev.value > 2) continue;
            int down = (ev.value != 0);
            int bit = -1;
            switch (ev.code){
                case SC_6: bit = 0; break;   // nahoru (otoceny displej - jako genesis)
                case SC_4: bit = 1; break;   // dolu
                case SC_2: bit = 2; break;   // vlevo
                case SC_8: bit = 3; break;   // vpravo
                case SC_1: bit = 4; break;   // palba
                case SC_ESC: if (down){ s_quit = 1; the_c64->RequestQuit(); } break;
            }
            if (bit >= 0){
                if (down) s_joy &= ~(1 << bit);
                else      s_joy |=  (1 << bit);
            }
        }
    }

    // 2) klavesnice - dva zdroje, prepinac g_c64_kbd_matrix (z menu):
    //    PSANI(0): /dev/tty0 ASCII -> klavesnicovy buffer C64 ($0277/$C6). Terminalove,
    //              bezvadne pro BASIC/INPUT; hry ctouci matici ale nereaguji.
    //    HRA(1):   evdev /dev/input/eventN down/up -> klavesnicova matice (jako skutecna
    //              C64 klavesnice) -> funguje i ve hrach (Test Drive apod.).
    //    Oba otevreme jednou; cteme podle rezimu (zadne dvojite vstupy).
    if (!s_kbd_tried){
        s_kbd_tried = 1;
        // evdev: zkus event4 (SIGMACHIP USB kbd), pak proskenuj event0..15
        for (int i = -1; i < 16 && s_evdev_fd < 0; i++){
            char p[32]; snprintf(p, sizeof(p), "/dev/input/event%d", i < 0 ? 4 : i);
            int f = open(p, O_RDONLY | O_NONBLOCK); if (f < 0) continue;
            unsigned long bits[(KEY_MAX+1)/(8*sizeof(long))] = {0}; int ok = 0;
            if (ioctl(f, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) >= 0){
                #define TBIT(b) ((bits[(b)/(8*sizeof(long))]>>((b)%(8*sizeof(long))))&1UL)
                ok = TBIT(KEY_A) && TBIT(KEY_SPACE) && TBIT(KEY_LEFTSHIFT);
                #undef TBIT
            }
            if (ok){ s_evdev_fd = f; printf("[FRODO] klavesnice evdev %s\n", p); fflush(stdout); }
            else close(f);
        }
        // tty0 (vzdy): PSANI=buffer, nebo HRA=matice kdyz evdev nedostupny pro MAINAPP.
        s_tty0_fd = open("/dev/tty0", O_RDONLY | O_NONBLOCK);
        if (s_tty0_fd >= 0){
            struct termios t; if (tcgetattr(s_tty0_fd,&t)==0){ cfmakeraw(&t); tcsetattr(s_tty0_fd,TCSANOW,&t); }
            struct kbd_repeat kr; kr.delay = 90; kr.period = 40;  // rychly repeat (pro HRA-drzeni)
            ioctl(s_tty0_fd, KDKBDREP, &kr);
        }
        printf("[FRODO] klavesnice: evdev=%s tty0=%s rezim=%s\n",
               s_evdev_fd>=0?"ok":"-", s_tty0_fd>=0?"ok":"-", g_c64_kbd_matrix?"HRA":"PSANI"); fflush(stdout);
    }

    if (g_c64_kbd_matrix){
        // HRA: evdev down/up (kdyz je node citelny), jinak tty0 ASCII -> matice s drzenim.
        if (s_evdev_fd >= 0){
            struct input_event ev;
            while (read(s_evdev_fd, &ev, sizeof(ev)) == (int)sizeof(ev)){
                if (ev.type != EV_KEY || ev.value == 2) continue;  // 2 = autorepeat
                int c64 = linux_to_c64(ev.code);
                if (c64 >= 0) apply_c64_key(key_matrix, rev_matrix, c64, ev.value == 0);
            }
        } else if (s_tty0_fd >= 0){
            unsigned char ch; static int esc = 0;
            while (read(s_tty0_fd, &ch, 1) == 1){
                int c64 = -1;
                if (esc == 1){ esc = (ch == '[') ? 2 : 0; continue; }
                else if (esc == 2){ esc = 0;
                    switch (ch){ case 'A': c64=MATRIX(0,7)|0x80; break; case 'B': c64=MATRIX(0,7); break;
                                 case 'C': c64=MATRIX(0,2);      break; case 'D': c64=MATRIX(0,2)|0x80; break; } }
                else if (ch == 0x1B){ esc = 1; continue; }
                else c64 = ascii_to_c64(ch);
                if (c64 < 0) continue;
                apply_c64_key(key_matrix, rev_matrix, c64, 0);    // stisk
                int slot = -1;
                for (int i=0;i<HOLD_MAX;i++) if (s_hold[i].ttl>0 && s_hold[i].key==c64){ slot=i; break; }
                if (slot<0) for (int i=0;i<HOLD_MAX;i++) if (s_hold[i].ttl==0){ slot=i; break; }
                if (slot>=0){ s_hold[slot].key=c64; s_hold[slot].ttl=HOLD_FRAMES; }
            }
            for (int i=0;i<HOLD_MAX;i++) if (s_hold[i].ttl>0 && --s_hold[i].ttl==0)
                apply_c64_key(key_matrix, rev_matrix, s_hold[i].key, 1);  // uvolni po pauze
        }
    } else if (s_tty0_fd >= 0 && the_c64 && the_c64->RAM){
        // PSANI: tty0 ASCII -> klavesnicovy buffer C64
        unsigned char ch; static int esc = 0;
        while (the_c64->RAM[0xC6] < 9 && read(s_tty0_fd, &ch, 1) == 1){
            int pet = 0;
            if (esc == 1){ esc = (ch == '[') ? 2 : 0; continue; }
            else if (esc == 2){ esc = 0;
                switch (ch){ case 'A': pet=0x91; break; case 'B': pet=0x11; break;
                             case 'C': pet=0x1D; break; case 'D': pet=0x9D; break; } }
            else if (ch == 0x1B){ esc = 1; continue; }
            else pet = ascii_to_petscii(ch);
            if (pet > 0){ uint8_t c = the_c64->RAM[0xC6]; the_c64->RAM[0x0277+c] = (uint8_t)pet; the_c64->RAM[0xC6] = c+1; }
        }
    }
#endif
    *joystick = s_joy;   // active-low -> Joystick2 (port 2)
}

bool Display::NumLock() { return false; }   // joykey -> port 2

// --- UI stuby (nekreslime overlay/LED/notifikace) ---
void Display::Pause() {}
void Display::Resume() {}
void Display::NewPrefs(const Prefs *) { }
void Display::SetLEDs(int,int,int,int) {}
void Display::SetSpeedometer(int) {}
void Display::ShowNotification(std::string s) { printf("[FRODO] %s\n", s.c_str()); fflush(stdout); }

#ifdef FRODO_HOSTTEST
static void dump_ppm_and_quit(C64 *c64)
{
    FILE *f = fopen("hosttest.ppm", "wb");
    if (f){
        fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
        for (int i = 0; i < SCREEN_W*SCREEN_H; i++){
            uint16_t c = s_frame[i];
            unsigned char rgb[3] = {
                (unsigned char)(((c>>11)&0x1F)<<3),
                (unsigned char)(((c>>5)&0x3F)<<2),
                (unsigned char)((c&0x1F)<<3) };
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
        printf("[TEST] -> hosttest.ppm\n"); fflush(stdout);
    }
    c64->RequestQuit();
}
#endif
