// cr_sdl.c - SDL2 frontend of CS retro 8bit for Linux PC (and WSL2/WSLg on Windows).
// Replaces cr_main.c (PAX S920 frontend). The emulator cores (m_*.c) are used unchanged
// through the Machine interface in machine.h.
//
//   csretro [ondra|pmd85|mato|iq151|tns|hc08] [-o N] [-s SCALE] [-f] [-m] [file]
//
// Keys while running:
//   PC keyboard          -> emulated keyboard (by position, same mapping as the PAX USB keyboard)
//   Esc / F1             -> pause menu (unless the machine uses that key: Mato Esc, PMD/TNS F1)
//   Pause, ScrollLock, Menu key, Ctrl+Q -> pause menu (always)
//   F11 or Alt+Enter     -> fullscreen on/off
//   Ctrl+K               -> on-screen keyboard of the machine (mouse clickable)
//   Numpad 8/2/4/6, 5/0  -> joystick / cursor + fire (like the PAX PIN pad), also a game controller
//   Drop a file on the window -> insert tape / program / disk
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include <linux/input.h>
#include "machine.h"
#include "cr_font.h"

#define CR_VERSION "sdl-0.3"

#if !SDL_VERSION_ATLEAST(2, 0, 18)
// older SDL (Ubuntu 20.04): map window coordinates to the logical canvas by hand
static void SDL_RenderWindowToLogical(SDL_Renderer *r, int wx, int wy, float *lx, float *ly){
    int lw, lh, ow, oh; SDL_RenderGetLogicalSize(r, &lw, &lh);
    SDL_Window *w = SDL_RenderGetWindow(r); SDL_GetWindowSize(w, &ow, &oh);
    if (!lw || !lh){ *lx = wx; *ly = wy; return; }
    float s = (float)ow / lw < (float)oh / lh ? (float)ow / lw : (float)oh / lh;
    float ox = (ow - lw * s) / 2, oy = (oh - lh * s) / 2;
    *lx = (wx - ox) / s; *ly = (wy - oy) / s;
}
#endif

static const Machine *const MACH[] = { &m_ondra, &m_pmd85, &m_mato, &m_iq151, &m_tns, &m_hc08, &m_sapi };
#define NMACH ((int)(sizeof(MACH) / sizeof(MACH[0])))
static const Machine *M = &m_ondra;
static int g_mi = 0;

// ---------------------------------------------------------------- files
static char g_home[512];           // data folder: $CSRETRO_DIR or ~/.csretro
static char g_cfg[600], g_save[600], g_dir[1024];
static int  g_opt[8], g_sound = 1, g_volume = 100, g_scale = 2, g_full = 0;

int cr_load_file(const char *path, uint8_t *buf, int max){
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    int n = (int)fread(buf, 1, max, f);
    fclose(f);
    return n;
}

static void mkdirs(const char *p){
    char t[1024]; snprintf(t, sizeof(t), "%s", p);
    for (char *s = t + 1; *s; s++) if (*s == '/'){ *s = 0; mkdir(t, 0777); *s = '/'; }
    mkdir(t, 0777);
}

static void cfg_load(void){
    FILE *f = fopen(g_cfg, "r"); if (!f) return;
    char k[32]; int v;
    while (fscanf(f, "%31s %d", k, &v) == 2){
        if (!strcmp(k, "machine") && v >= 0 && v < NMACH) g_mi = v;
        else if (!strcmp(k, "sound")) g_sound = !!v;
        else if (!strcmp(k, "volume") && v >= 0 && v <= 200) g_volume = v;
        else if (!strcmp(k, "scale") && v >= 1 && v <= 6) g_scale = v;
        else if (!strncmp(k, "opt", 3)){ int i = atoi(k + 3); if (i >= 0 && i < NMACH && v >= 0 && v < MACH[i]->opt_count) g_opt[i] = v; }
    }
    fclose(f);
}
static void cfg_save(void){
    FILE *f = fopen(g_cfg, "w"); if (!f) return;
    fprintf(f, "machine %d\nsound %d\nvolume %d\nscale %d\n", g_mi, g_sound, g_volume, g_scale);
    for (int i = 0; i < NMACH; i++) fprintf(f, "opt%d %d\n", i, g_opt[i]);
    fclose(f);
}
static void set_machine(int i){
    g_mi = i; M = MACH[i];
    char d[1024]; snprintf(d, sizeof(d), "%s/%s", g_home, M->id); mkdirs(d);
    snprintf(g_dir, sizeof(g_dir), "%s", d);
}

// ---------------------------------------------------------------- video
// One RGB565 canvas, scaled by SDL to the window. Emulator picture is drawn 2x (max 320x256 -> 640x512).
// Menus use a 640x512 canvas. During emulation the canvas is the machine's native picture 1:1
// (Ondra 320x256, PMD 85 / Mato 288x256, IQ 151 / TNS GC / HC-08 512x256 - all 256 lines, nothing cropped)
// and the window is exactly g_scale x that size. Integer scaling only, same factor on X and Y.
#define CW_MENU 640
#define CW_MAX 1024
#define CH_EMU 512                 // menu canvas height
#define CH_KB 200
#define KB_H 100                   // on-screen keyboard height in native pixels
static uint16_t g_canvas[CW_MAX * (CH_EMU + CH_KB)];
static int g_cw = CW_MENU, g_lw = CW_MENU, g_eh = 256;
static int g_ch = CH_EMU;          // current canvas height (with keyboard: CH_EMU + CH_KB)
#define CW g_cw
static SDL_Window *g_win;
static SDL_Renderer *g_ren;
static SDL_Texture *g_tex;
static int g_quit = 0, g_relayout = 1;

static int g_win_lw, g_win_ch, g_win_sc;   // what the window was last sized for
static void video_layout_ex(int resize){
    SDL_RenderSetLogicalSize(g_ren, g_lw, g_ch);
    // emulation: only whole-number scaling (same factor for X and Y, rest of a window/fullscreen = black border)
    SDL_RenderSetIntegerScale(g_ren, resize ? SDL_TRUE : SDL_FALSE);
    if (!resize) return;                    // menus: keep the window, letterbox the 640x512 menu into it
    if (!g_relayout && g_lw == g_win_lw && g_ch == g_win_ch && g_scale == g_win_sc) return;
    g_relayout = 0;
    g_win_lw = g_lw; g_win_ch = g_ch; g_win_sc = g_scale;
    if (!g_full){
        int sc = g_scale;
        SDL_Rect u; int di = SDL_GetWindowDisplayIndex(g_win);
        if (SDL_GetDisplayUsableBounds(di < 0 ? 0 : di, &u) == 0)      // too big for the desktop: next smaller whole factor
            while (sc > 1 && (g_lw * sc > u.w || g_ch * sc > u.h - 40)) sc--;
        int w = g_lw * sc, h = g_ch * sc;
        SDL_SetWindowSize(g_win, w, h);
        SDL_SetWindowPosition(g_win, SDL_WINDOWPOS_CENTERED_DISPLAY(di < 0 ? 0 : di), SDL_WINDOWPOS_CENTERED_DISPLAY(di < 0 ? 0 : di));
    }
}
static void video_layout(void){ video_layout_ex(1); }
// canvas for the menus / for the running machine (native size x2)
static void mode_menu(void){ g_cw = g_lw = CW_MENU; g_ch = CH_EMU; video_layout_ex(0); }
static void mode_emu(int kb){
    g_cw = g_lw = M->w; g_eh = M->h;          // native size, no aspect correction: square pixels on both axes
    g_ch = kb ? g_eh + KB_H : g_eh;
    video_layout();
}
static void win_to_canvas(int wx, int wy, int *cx, int *cy){
    float fx, fy; SDL_RenderWindowToLogical(g_ren, wx, wy, &fx, &fy);
    *cx = (int)(fx * g_cw / g_lw); *cy = (int)fy;
}
static void present(void){
    SDL_Rect r = { 0, 0, CW, g_ch };
    SDL_UpdateTexture(g_tex, &r, g_canvas, CW * 2);   // canvas stride = current width
    SDL_RenderClear(g_ren);
    SDL_Rect s = { 0, 0, CW, g_ch };
    SDL_RenderCopy(g_ren, g_tex, &s, NULL);
    SDL_RenderPresent(g_ren);
}
static void toggle_full(void){
    g_full = !g_full;
    SDL_SetWindowFullscreen(g_win, g_full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    g_relayout = 1; video_layout_ex(g_cw != CW_MENU || g_win_lw == 0);
}
static void fill_rect(int x, int y, int w, int h, uint16_t c){
    for (int j = y; j < y + h; j++){
        if (j < 0 || j >= g_ch) continue;
        for (int i = x; i < x + w; i++) if (i >= 0 && i < CW) g_canvas[j * CW + i] = c;
    }
}
static void draw_char(int x, int y, char ch, uint16_t c, int sc){
    if (ch < 32 || ch > 126) ch = '?';
    const unsigned char *g = crf_font[ch - 32];
    for (int r = 0; r < CRF_H; r++) for (int b = 0; b < CRF_W; b++)
        if (g[r] & (0x80 >> b)) fill_rect(x + b * sc, y + r * sc, sc, sc, c);
}
static void draw_text(int x, int y, const char *s, uint16_t c, int sc, int max){
    for (int i = 0; s[i] && (max <= 0 || i < max); i++) draw_char(x + i * CRF_W * sc, y, s[i], c, sc);
}
// emulation canvas = the machine's native picture 1:1 (all M->h lines, e.g. 256), scaled by an integer factor
static void render_emu(void){
    const uint16_t *v = M->video();
    for (int y = 0; y < M->h; y++) memcpy(g_canvas + y * CW, v + y * M->w, (size_t)M->w * 2);
}

// ---------------------------------------------------------------- input state (same model as cr_main.c)
#define MAXK 160
#define HOLD_FRAMES 4
static uint8_t g_kdown[MAXK], g_khold[MAXK], g_latch[MAXK], g_kvis[MAXK];
static uint8_t g_jdown[5], g_jhold[5];
static int g_kbd_show = 0, g_req_menu = 0;
static SDL_GameController *g_pad;

static void key_press(int i){ if (i < 0 || i >= MAXK) return; g_kdown[i] = 1; g_khold[i] = HOLD_FRAMES; }
static void key_release(int i){ if (i < 0 || i >= MAXK) return; g_kdown[i] = 0; }
static void joy_set(int b, int on){ g_jdown[b] = on; if (on) g_jhold[b] = HOLD_FRAMES; }
static void input_clear(void){
    memset(g_kdown, 0, sizeof(g_kdown)); memset(g_khold, 0, sizeof(g_khold)); memset(g_latch, 0, sizeof(g_latch));
    memset(g_jdown, 0, sizeof(g_jdown)); memset(g_jhold, 0, sizeof(g_jhold));
}
static void combo_flush(void);
static void input_apply(void){
    uint8_t down[MAXK];
    combo_flush();
    for (int i = 0; i < M->nkeys && i < MAXK; i++){
        down[i] = g_kdown[i] || g_khold[i] > 0 || g_latch[i];
        if (g_khold[i] > 0) g_khold[i]--;
    }
    int j = 0;
    for (int b = 0; b < 5; b++){ if (g_jdown[b] || g_jhold[b] > 0) j |= 1 << b; if (g_jhold[b] > 0) g_jhold[b]--; }
    M->keys_apply(down, j);
    memcpy(g_kvis, down, M->nkeys < MAXK ? M->nkeys : MAXK);
}

// SDL scancode -> Linux evdev code (what the cores' otg_key() expects)
static int sdl_to_linux(SDL_Scancode s){
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z){
        static const int L[26] = { KEY_A,KEY_B,KEY_C,KEY_D,KEY_E,KEY_F,KEY_G,KEY_H,KEY_I,KEY_J,KEY_K,KEY_L,KEY_M,
                                   KEY_N,KEY_O,KEY_P,KEY_Q,KEY_R,KEY_S,KEY_T,KEY_U,KEY_V,KEY_W,KEY_X,KEY_Y,KEY_Z };
        return L[s - SDL_SCANCODE_A];
    }
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return KEY_1 + (s - SDL_SCANCODE_1);
    if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F10) return KEY_F1 + (s - SDL_SCANCODE_F1);
    switch (s){
        case SDL_SCANCODE_0: return KEY_0;
        case SDL_SCANCODE_RETURN: return KEY_ENTER;      case SDL_SCANCODE_KP_ENTER: return KEY_KPENTER;
        case SDL_SCANCODE_ESCAPE: return KEY_ESC;        case SDL_SCANCODE_BACKSPACE: return KEY_BACKSPACE;
        case SDL_SCANCODE_TAB: return KEY_TAB;           case SDL_SCANCODE_SPACE: return KEY_SPACE;
        case SDL_SCANCODE_MINUS: return KEY_MINUS;       case SDL_SCANCODE_EQUALS: return KEY_EQUAL;
        case SDL_SCANCODE_LEFTBRACKET: return KEY_LEFTBRACE; case SDL_SCANCODE_RIGHTBRACKET: return KEY_RIGHTBRACE;
        case SDL_SCANCODE_BACKSLASH: return KEY_BACKSLASH; case SDL_SCANCODE_NONUSHASH: return KEY_BACKSLASH;
        case SDL_SCANCODE_SEMICOLON: return KEY_SEMICOLON; case SDL_SCANCODE_APOSTROPHE: return KEY_APOSTROPHE;
        case SDL_SCANCODE_GRAVE: return KEY_GRAVE;       case SDL_SCANCODE_COMMA: return KEY_COMMA;
        case SDL_SCANCODE_PERIOD: return KEY_DOT;        case SDL_SCANCODE_SLASH: return KEY_SLASH;
        case SDL_SCANCODE_NONUSBACKSLASH: return KEY_102ND;
        case SDL_SCANCODE_CAPSLOCK: return KEY_CAPSLOCK;
        case SDL_SCANCODE_F11: return KEY_F11;           case SDL_SCANCODE_F12: return KEY_F12;
        case SDL_SCANCODE_PAUSE: return KEY_PAUSE;       case SDL_SCANCODE_SCROLLLOCK: return KEY_SCROLLLOCK;
        case SDL_SCANCODE_INSERT: return KEY_INSERT;     case SDL_SCANCODE_DELETE: return KEY_DELETE;
        case SDL_SCANCODE_HOME: return KEY_HOME;         case SDL_SCANCODE_END: return KEY_END;
        case SDL_SCANCODE_PAGEUP: return KEY_PAGEUP;     case SDL_SCANCODE_PAGEDOWN: return KEY_PAGEDOWN;
        case SDL_SCANCODE_RIGHT: return KEY_RIGHT;       case SDL_SCANCODE_LEFT: return KEY_LEFT;
        case SDL_SCANCODE_DOWN: return KEY_DOWN;         case SDL_SCANCODE_UP: return KEY_UP;
        case SDL_SCANCODE_LCTRL: return KEY_LEFTCTRL;    case SDL_SCANCODE_RCTRL: return KEY_RIGHTCTRL;
        case SDL_SCANCODE_LSHIFT: return KEY_LEFTSHIFT;  case SDL_SCANCODE_RSHIFT: return KEY_RIGHTSHIFT;
        case SDL_SCANCODE_LALT: return KEY_LEFTALT;      case SDL_SCANCODE_RALT: return KEY_RIGHTALT;
        default: return -1;
    }
}
// numpad = PIN pad: joystick bits 0 right, 1 left, 2 down, 3 up, 4 fire
static int numpad_joy(SDL_Scancode s){
    switch (s){
        case SDL_SCANCODE_KP_6: return 0; case SDL_SCANCODE_KP_4: return 1;
        case SDL_SCANCODE_KP_2: return 2; case SDL_SCANCODE_KP_8: return 3;
        case SDL_SCANCODE_KP_5: case SDL_SCANCODE_KP_0: return 4;
        default: return -1;
    }
}

// ---------------------------------------------------------------- on-screen keyboard (mouse)
static void kb_rect(int k, int *x, int *y, int *w, int *h){
    const CrKey *K = &M->keys[k];
    int cw = CW / M->kb_cols, rh = KB_H / M->kb_rows;
    *x = K->col * cw; *y = g_eh + K->row * rh; *w = (K->w ? K->w : 1) * cw - 2; *h = rh - 2;
}
static void kb_draw(void){
    fill_rect(0, g_eh, CW, KB_H, 0x2104);
    for (int k = 0; k < M->nkeys; k++){
        int x, y, w, h; kb_rect(k, &x, &y, &w, &h);
        int on = k < MAXK && (g_kvis[k] || g_latch[k]);
        fill_rect(x, y, w, h, on ? cr_rgb(230, 160, 40) : cr_rgb(70, 70, 80));
        const char *l = M->keys[k].lab; int n = (int)strlen(l);
        int sc = 1;
        draw_text(x + (w - n * CRF_W * sc) / 2, y + (h - CRF_H * sc) / 2, l, 0xFFFF, sc, 0);
    }
}
static int g_mouse_key = -1;
static void kb_mouse(int down, int mx, int my){
    if (!down){ if (g_mouse_key >= 0){ key_release(g_mouse_key); g_mouse_key = -1; } return; }
    for (int k = 0; k < M->nkeys && k < MAXK; k++){
        int x, y, w, h; kb_rect(k, &x, &y, &w, &h);
        if (mx >= x && mx < x + w && my >= y && my < y + h){
            if (M->keys[k].mod){ g_latch[k] = !g_latch[k]; return; }   // SHIFT, CTRL ... stay pressed
            key_press(k); g_mouse_key = k;
            // sticky modifiers release after the next normal key
            return;
        }
    }
}
static void kb_release_latches(void){ for (int k = 0; k < M->nkeys && k < MAXK; k++) if (M->keys[k].mod) g_latch[k] = 0; }
static void set_kbd(int on){ g_kbd_show = on; mode_emu(on); }

// ---------------------------------------------------------------- audio
static SDL_AudioDeviceID g_adev;
static void audio_open(void){
    if (g_adev || !g_sound) return;
    SDL_AudioSpec want = {0}, have;
    want.freq = SND_RATE; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 512;
    g_adev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_adev){ fprintf(stderr, "[CR] audio: %s\n", SDL_GetError()); return; }
    SDL_PauseAudioDevice(g_adev, 0);
}
static void audio_close(void){ if (g_adev){ SDL_CloseAudioDevice(g_adev); g_adev = 0; } }
static void audio_frame(void){
    static short buf[SND_FRAME];
    M->audio(buf, SND_FRAME);
    if (!g_adev) return;
    for (int i = 0; i < SND_FRAME; i++){
        int v = buf[i] * g_volume / 100;
        buf[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    }
    // keep latency low: at most ~6 frames queued
    if (SDL_GetQueuedAudioSize(g_adev) < 6 * sizeof(buf)) SDL_QueueAudio(g_adev, buf, sizeof(buf));
}

// ---------------------------------------------------------------- menus
enum { NAV_NONE, NAV_UP, NAV_DOWN, NAV_LEFT, NAV_RIGHT, NAV_OK, NAV_BACK, NAV_ESC, NAV_CLICK };
static int g_click_y;
static char *g_drop;               // file dropped on the window

static int nav_wait(void){
    SDL_Event e;
    for (;;){
        if (!SDL_WaitEventTimeout(&e, 100)){ if (g_quit) return NAV_ESC; continue; }
        switch (e.type){
            case SDL_QUIT: g_quit = 1; return NAV_ESC;
            case SDL_DROPFILE: free(g_drop); g_drop = e.drop.file; return NAV_NONE;
            case SDL_WINDOWEVENT: return NAV_NONE;          // redraw
            case SDL_MOUSEBUTTONDOWN:
                if (e.button.button == SDL_BUTTON_LEFT){ g_click_y = e.button.y; return NAV_CLICK; }
                if (e.button.button == SDL_BUTTON_RIGHT) return NAV_BACK;
                break;
            case SDL_MOUSEWHEEL: return e.wheel.y > 0 ? NAV_UP : NAV_DOWN;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (e.cbutton.button){
                    case SDL_CONTROLLER_BUTTON_DPAD_UP: return NAV_UP;   case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return NAV_DOWN;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return NAV_LEFT; case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return NAV_RIGHT;
                    case SDL_CONTROLLER_BUTTON_A: return NAV_OK; case SDL_CONTROLLER_BUTTON_B: return NAV_BACK;
                    case SDL_CONTROLLER_BUTTON_START: return NAV_ESC;
                }
                break;
            case SDL_KEYDOWN: {
                SDL_Scancode s = e.key.keysym.scancode;
                if (s == SDL_SCANCODE_F11 || (s == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT))){ toggle_full(); return NAV_NONE; }
                switch (s){
                    case SDL_SCANCODE_UP: case SDL_SCANCODE_KP_8: return NAV_UP;
                    case SDL_SCANCODE_DOWN: case SDL_SCANCODE_KP_2: return NAV_DOWN;
                    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_KP_4: case SDL_SCANCODE_PAGEUP: return NAV_LEFT;
                    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_KP_6: case SDL_SCANCODE_PAGEDOWN: return NAV_RIGHT;
                    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_5: return NAV_OK;
                    case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_KP_0: return NAV_BACK;
                    case SDL_SCANCODE_ESCAPE: return NAV_ESC;
                    default: break;
                }
            } break;
        }
    }
}

#define MS 2                        // menu text scale
#define ROWH (CRF_H * MS + 6)
#define MTOP 56
// returns selected row, -1 = Esc. *lr = -1 / +1 when a < value > row was changed with left/right
static int menu_list(const char *title, const char **rows, int n, int *cur, int *lr, const char **help, int nhelp){
    int top = 0, vis = (CH_EMU - MTOP - 16 - nhelp * (CRF_H + 4)) / ROWH;
    if (*cur >= n) *cur = n - 1; if (*cur < 0) *cur = 0;
    for (;;){
        if (*cur < top) top = *cur; if (*cur >= top + vis) top = *cur - vis + 1;
        mode_menu();
        fill_rect(0, 0, CW, CH_EMU, cr_rgb(16, 24, 48));
        fill_rect(0, 0, CW, 40, cr_rgb(40, 70, 140));
        draw_text(12, 8, title, 0xFFFF, MS, 52);
        for (int i = top; i < n && i < top + vis; i++){
            int y = MTOP + (i - top) * ROWH;
            if (i == *cur) fill_rect(4, y - 3, CW - 8, ROWH, cr_rgb(230, 160, 40));
            draw_text(16, y, rows[i], i == *cur ? 0 : 0xFFFF, MS, 50);
        }
        for (int i = 0; i < nhelp; i++) if (help[i])
            draw_text(12, CH_EMU - (nhelp - i) * (CRF_H + 4) - 4, help[i], cr_rgb(160, 180, 220), 1, 104);
        present();
        int a = nav_wait();
        if (g_quit) return -1;
        if (g_drop) return -2;
        *lr = 0;
        switch (a){
            case NAV_UP: *cur = (*cur + n - 1) % n; break;
            case NAV_DOWN: *cur = (*cur + 1) % n; break;
            case NAV_LEFT: if (strchr(rows[*cur], '<')){ *lr = -1; return *cur; } break;
            case NAV_RIGHT: if (strchr(rows[*cur], '<')){ *lr = 1; return *cur; } break;
            case NAV_OK: return *cur;
            case NAV_BACK: case NAV_ESC: return -1;
            case NAV_CLICK: {
                int wx_, wy; win_to_canvas(0, g_click_y, &wx_, &wy);
                int r = top + (wy - MTOP + 3) / ROWH;
                if (wy >= MTOP - 3 && r >= 0 && r < n && r < top + vis){ *cur = r; return r; }
            } break;
        }
    }
}
static void show_msg(const char *title, const char *msg){
    const char *rows[] = { msg };
    int c = 0, lr; menu_list(title, rows, 1, &c, &lr, NULL, 0);
}

// file browser
#define MAXE 2048
static char *g_ent[MAXE]; static int g_nent;
static int has_ext(const char *name, const char *exts){
    const char *d = strrchr(name, '.'); if (!d) return 0;
    size_t n = strlen(d);
    for (const char *p = exts; (p = strchr(p, '.')); p++){
        const char *q = strchr(p + 1, '.'); size_t l = q ? (size_t)(q - p) : strlen(p);
        if (l == n && !strncasecmp(p, d, n)) return 1;
    }
    return 0;
}
static int ent_cmp(const void *a, const void *b){
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    int dx = x[strlen(x) - 1] == '/', dy = y[strlen(y) - 1] == '/';
    if (dx != dy) return dy - dx;
    return strcasecmp(x, y);
}
static void scan_dir(const char *dir){
    for (int i = 0; i < g_nent; i++) free(g_ent[i]);
    g_nent = 0;
    g_ent[g_nent++] = strdup("../");
    DIR *d = opendir(dir); if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && g_nent < MAXE){
        if (e->d_name[0] == '.') continue;
        char p[2048]; snprintf(p, sizeof(p), "%s/%s", dir, e->d_name);
        struct stat st; if (stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)){ char t[300]; snprintf(t, sizeof(t), "%s/", e->d_name); g_ent[g_nent++] = strdup(t); }
        else if (has_ext(e->d_name, M->exts)) g_ent[g_nent++] = strdup(e->d_name);
    }
    closedir(d);
    qsort(g_ent + 1, g_nent - 1, sizeof(char *), ent_cmp);
}
static int browse(char *out, size_t osz){
    int cur = 0;
    for (;;){
        scan_dir(g_dir);
        char title[80]; snprintf(title, sizeof(title), "%s - soubor (%s)", M->name, M->exts);
        char where[110]; snprintf(where, sizeof(where), "%.100s", g_dir);
        const char *help[] = { where, "Enter = vybrat, Backspace = zpet, nebo pretahni soubor do okna" };
        int lr, r = menu_list(title, (const char **)g_ent, g_nent, &cur, &lr, help, 2);
        if (r == -2){ snprintf(out, osz, "%s", g_drop); free(g_drop); g_drop = NULL; return 1; }
        if (r < 0) return 0;
        const char *e = g_ent[r];
        if (!strcmp(e, "../")){
            char *s = strrchr(g_dir, '/');
            if (s && s != g_dir) *s = 0; else snprintf(g_dir, sizeof(g_dir), "/");
            cur = 0; continue;
        }
        if (e[strlen(e) - 1] == '/'){
            size_t l = strlen(g_dir);
            snprintf(g_dir + l, sizeof(g_dir) - l, "%s%.*s", (l && g_dir[l - 1] == '/') ? "" : "/", (int)strlen(e) - 1, e);
            cur = 0; continue;
        }
        snprintf(out, osz, "%s/%s", g_dir, e);
        return 1;
    }
}

// ---------------------------------------------------------------- running a machine
static void state_path(char *out, size_t osz){ snprintf(out, osz, "%s/%s.sta", g_save, M->id); }

static int quick_menu(void){
    static int cur = 0;
    char sp[700]; state_path(sp, sizeof(sp));
    int ret = 1;
    audio_close();
    int kb = g_kbd_show;
    for (;;){
        char kbs[40], snd[40], st[60];
        snprintf(kbs, sizeof(kbs), "Klavesnice: %s", kb ? "schovat" : "ukazat");
        snprintf(snd, sizeof(snd), "Hlasitost: < %d %% >", g_volume);
        const char *s = M->status ? M->status() : NULL;
        snprintf(st, sizeof(st), "%s", s ? s : M->name);
        enum { Q_CONT, Q_KB, Q_VOL, Q_MEDIA, Q_SAVE, Q_LOAD, Q_RESET, Q_QUIT, Q_N };
        const char *rows[Q_N] = { "Pokracovat", kbs, snd, "Vlozit kazetu / program", "Ulozit stav", "Nahrat stav", "Reset", "Konec" };
        const char *help[] = { st, "Esc = pokracovat" };
        int lr, r = menu_list("PAUZA", rows, Q_N, &cur, &lr, help, 2);
        if (g_quit){ ret = 0; break; }
        if (r == -2){ int ok = M->media_insert(g_drop); free(g_drop); g_drop = NULL; show_msg("MEDIUM", ok ? "Vlozeno" : "Soubor nelze nacist"); if (ok) break; continue; }
        if (r < 0 || r == Q_CONT) break;
        if (r == Q_KB){ kb = !kb; break; }
        if (r == Q_VOL){ g_volume += (lr < 0 ? -10 : 10); if (g_volume < 0) g_volume = 0; if (g_volume > 200) g_volume = 200; cfg_save(); continue; }
        if (r == Q_MEDIA){
            char path[2048];
            if (browse(path, sizeof(path))){
                int ok = M->media_insert(path);
                printf("[CR] insert %s -> %d\n", path, ok);
                show_msg("MEDIUM", ok ? "Vlozeno" : "Soubor nelze nacist");
                if (ok) break;
            }
            continue;
        }
        if (r == Q_SAVE){ mkdirs(g_save); int ok = M->save_state(sp); show_msg("ULOZENI", ok ? "Stav ulozen" : "Chyba ukladani (tento stroj neumi)"); break; }
        if (r == Q_LOAD){ int ok = access(sp, F_OK) == 0 && M->load_state(sp); if (!ok){ show_msg("NAHRANI", "Zadny ulozeny stav"); continue; } break; }
        if (r == Q_RESET){ M->reset(); break; }
        if (r == Q_QUIT){ ret = 0; break; }
    }
    input_clear();
    set_kbd(kb);
    if (ret && g_sound) audio_open();
    return ret;
}

// key combinations (Ondra: digits = 0-9 + top row, symbols = SYM + key): modifier now, the key COMBO_DELAY
// frames later (the Ondra ROM only takes SYM when it is held before the key); machine Shift released meanwhile
#define COMBO_DELAY 3
static int g_cp_key = -1, g_cp_frames, g_cp_rel, g_cp_mods[3], g_cp_nmods;
static void combo_flush(void){
    if (g_cp_key < 0 || --g_cp_frames > 0) return;
    key_press(g_cp_key);
    for (int i = 0; i < g_cp_nmods; i++) if (g_khold[g_cp_mods[i]] < HOLD_FRAMES + 1) g_khold[g_cp_mods[i]] = HOLD_FRAMES + 1;
    if (g_cp_rel) key_release(g_cp_key);
    g_cp_key = -1;
}
static int combo_key(int code, int down, int shift){              // 1 = handled as a combination
    static int combo[KEY_MAX + 1][3], combo_n[KEY_MAX + 1];
    if (code < 0 || code > KEY_MAX || !(combo_n[code] || (down && M->otg_combo))) return 0;
    int sh_l = M->otg_key(KEY_LEFTSHIFT), sh_r = M->otg_key(KEY_RIGHTSHIFT);
    if (down && !combo_n[code]){
        int n = M->otg_combo(code, shift, combo[code]);
        if (n <= 0) return 0;
        combo_n[code] = n;
        if (sh_l >= 0){ key_release(sh_l); g_khold[sh_l] = 0; }
        if (sh_r >= 0){ key_release(sh_r); g_khold[sh_r] = 0; }
        if (g_cp_key >= 0){ g_cp_frames = 1; combo_flush(); }
        for (int i = 0; i < n - 1; i++) key_press(combo[code][i]);
        if (n == 1) key_press(combo[code][0]);
        else { g_cp_key = combo[code][n - 1]; g_cp_frames = COMBO_DELAY; g_cp_rel = 0;
               g_cp_nmods = n - 1; for (int i = 0; i < n - 1; i++) g_cp_mods[i] = combo[code][i]; }
        return 1;
    }
    if (!down && combo_n[code]){
        int n = combo_n[code];
        if (n > 1 && g_cp_key == combo[code][n - 1]){
            g_cp_rel = 1;
            for (int i = 0; i < n - 1; i++){ key_release(combo[code][i]); g_khold[combo[code][i]] = g_cp_frames + HOLD_FRAMES + 1; }
        } else for (int i = 0; i < n; i++){
            key_release(combo[code][i]);
            if (i < n - 1 && g_khold[combo[code][i]] < HOLD_FRAMES) g_khold[combo[code][i]] = HOLD_FRAMES;
        }
        combo_n[code] = 0;
        if (shift){ key_press(sh_l); }
        return 1;
    }
    return combo_n[code] != 0;
}
static void handle_key(const SDL_KeyboardEvent *k, int down){
    SDL_Scancode s = k->keysym.scancode;
    if (down && !k->repeat){
        if (s == SDL_SCANCODE_F11 || (s == SDL_SCANCODE_RETURN && (k->keysym.mod & KMOD_ALT))){ toggle_full(); return; }
        if ((k->keysym.mod & KMOD_CTRL) && s == SDL_SCANCODE_K){ set_kbd(!g_kbd_show); return; }
        if ((k->keysym.mod & KMOD_CTRL) && s == SDL_SCANCODE_Q){ g_req_menu = 1; return; }
        if (s == SDL_SCANCODE_APPLICATION){ g_req_menu = 1; return; }
    }
    if (k->repeat) return;
    int j = numpad_joy(s);
    if (j >= 0){ joy_set(j, down); return; }
    if (s == SDL_SCANCODE_KP_ENTER){ if (down) key_press(M->key_enter); else key_release(M->key_enter); return; }
    int code = sdl_to_linux(s);
    if (code < 0) return;
    if ((code == KEY_ESC || code == KEY_F1) && M->otg_key(code) < 0){ if (down) g_req_menu = 1; return; }
    if (code == KEY_PAUSE || code == KEY_SCROLLLOCK){ if (down) g_req_menu = 1; return; }
    if (combo_key(code, down, (SDL_GetModState() & KMOD_SHIFT) != 0)) return;
    int i = M->otg_key(code);
    if (i >= 0){ if (down){ key_press(i); } else key_release(i); }
}
static void handle_pad(const SDL_ControllerButtonEvent *b, int down){
    switch (b->button){
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: joy_set(0, down); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: joy_set(1, down); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: joy_set(2, down); break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: joy_set(3, down); break;
        case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_B: joy_set(4, down); break;
        case SDL_CONTROLLER_BUTTON_X: if (down) key_press(M->key_enter); else key_release(M->key_enter); break;
        case SDL_CONTROLLER_BUTTON_Y: if (down) key_press(M->key_space); else key_release(M->key_space); break;
        case SDL_CONTROLLER_BUTTON_START: if (down) g_req_menu = 1; break;
    }
}

static void run_machine(const char *media){
    M->start(g_opt[g_mi], media);
    printf("[CR] start %s, %s %s, media %s\n", M->name, M->opt_title, M->opt_name(g_opt[g_mi]), media ? media : "-");
    input_clear();
    set_kbd(g_kbd_show);
    if (g_sound) audio_open();
    const Uint64 freq = SDL_GetPerformanceFrequency(), frame = freq / 50;
    Uint64 t_next = SDL_GetPerformanceCounter(), t_stat = t_next;
    int frames = 0;
    char title[128];
    while (!g_quit){
        SDL_Event e;
        while (SDL_PollEvent(&e)){
            switch (e.type){
                case SDL_QUIT: g_quit = 1; break;
                case SDL_KEYDOWN: handle_key(&e.key, 1); break;
                case SDL_KEYUP: handle_key(&e.key, 0); break;
                case SDL_CONTROLLERBUTTONDOWN: handle_pad(&e.cbutton, 1); break;
                case SDL_CONTROLLERBUTTONUP: handle_pad(&e.cbutton, 0); break;
                case SDL_CONTROLLERDEVICEADDED: if (!g_pad) g_pad = SDL_GameControllerOpen(e.cdevice.which); break;
                case SDL_DROPFILE: {
                    int ok = M->media_insert(e.drop.file);
                    printf("[CR] insert %s -> %d\n", e.drop.file, ok);
                    SDL_free(e.drop.file);
                } break;
                case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
                    if (g_kbd_show && e.button.button == SDL_BUTTON_LEFT){
                        int cx, cy; win_to_canvas(e.button.x, e.button.y, &cx, &cy);
                        int was = g_mouse_key;
                        kb_mouse(e.type == SDL_MOUSEBUTTONDOWN, cx, cy);
                        if (e.type == SDL_MOUSEBUTTONUP && was >= 0) kb_release_latches();
                    }
                    break;
            }
        }
        if (g_quit) break;
        if (g_req_menu){
            g_req_menu = 0;
            if (!quick_menu()) break;
            t_next = SDL_GetPerformanceCounter();
        }
        input_apply();
        M->frame();
        render_emu();
        if (g_kbd_show) kb_draw();
        present();
        audio_frame();
        frames++;
        Uint64 t = SDL_GetPerformanceCounter();
        if (t - t_stat >= 2 * freq){
            const char *st = M->status ? M->status() : NULL;
            snprintf(title, sizeof(title), "CS retro 8bit - %s %dx%d  %.1f fps%s%s", M->name, M->w, M->h, frames * (double)freq / (t - t_stat), st ? "  " : "", st ? st : "");
            SDL_SetWindowTitle(g_win, title);
            t_stat = t; frames = 0;
        }
        t_next += frame;
        if (t_next > t){
            Uint32 ms = (Uint32)((t_next - t) * 1000 / freq);
            if (ms > 1) SDL_Delay(ms - 1);
            while (SDL_GetPerformanceCounter() < t_next) ;
        } else if (t - t_next > freq / 10) t_next = t;
    }
    audio_close();
    input_clear();
    SDL_SetWindowTitle(g_win, "CS retro 8bit");
}

static void machine_menu(void){
    static int cur = 0;
    while (!g_quit){
        char opt[64], demo[64];
        snprintf(opt, sizeof(opt), "%s: < %s >", M->opt_title, M->opt_name(g_opt[g_mi]));
        snprintf(demo, sizeof(demo), "Ukazka: %s", M->demo ? M->demo : "(zadna)");
        const char *rows[] = { "Spustit", opt, demo, "Vybrat program / kazetu", "Zpet" };
        char files[150]; snprintf(files, sizeof(files), "Obraz %dx%d, okno %dx%d | Soubory: %.80s", M->w, M->h,
                                  M->w * g_scale, M->h * g_scale, g_dir);
        const char *help[] = { M->help1, M->help2, files };
        int lr, r = menu_list(M->name, rows, 5, &cur, &lr, help, 3);
        if (r == -2){ char p[2048]; snprintf(p, sizeof(p), "%s", g_drop); free(g_drop); g_drop = NULL; cfg_save(); run_machine(p); continue; }
        if (r < 0 || r == 4) return;
        if (r == 2 && !M->demo) continue;
        if (r == 1){ int n = M->opt_count; g_opt[g_mi] = (g_opt[g_mi] + (lr < 0 ? n - 1 : 1)) % n; cfg_save(); continue; }
        if (r == 0){ cfg_save(); run_machine(NULL); }
        else if (r == 2){ cfg_save(); run_machine(":demo"); }
        else if (r == 3){ char path[2048]; if (browse(path, sizeof(path))){ cfg_save(); run_machine(path); } }
    }
}

static void main_menu(void){
    static int cur = 0;
    while (!g_quit){
        const char *rows[NMACH + 4];
        char snd[40], vol[40], sc[40];
        for (int i = 0; i < NMACH; i++) rows[i] = MACH[i]->name;
        snprintf(snd, sizeof(snd), "Zvuk: < %s >", g_sound ? "ZAP" : "VYP");
        snprintf(vol, sizeof(vol), "Hlasitost: < %d %% >", g_volume);
        snprintf(sc, sizeof(sc), "Okno: < %dx nativni >", g_scale);
        rows[NMACH] = snd; rows[NMACH + 1] = vol; rows[NMACH + 2] = sc; rows[NMACH + 3] = "Konec";
        const char *help[] = { "CS retro 8bit " CR_VERSION " - SDL2 (Linux / WSL)", "Sipky, Enter, Esc. F11 = cela obrazovka" };
        if (cur == 0) cur = g_mi;
        int lr, r = menu_list("CS RETRO 8BIT", rows, NMACH + 4, &cur, &lr, help, 2);
        if (r == -2){ free(g_drop); g_drop = NULL; continue; }
        if (r < 0 || r == NMACH + 3) return;
        if (r < NMACH){ set_machine(r); cfg_save(); machine_menu(); continue; }
        if (r == NMACH) g_sound = !g_sound;
        if (r == NMACH + 1){ g_volume += lr < 0 ? -10 : 10; if (g_volume < 0) g_volume = 0; if (g_volume > 200) g_volume = 200; }
        if (r == NMACH + 2){ g_scale += lr < 0 ? -1 : 1; if (g_scale < 1) g_scale = 1; if (g_scale > 6) g_scale = 6; }
        cfg_save();
    }
}

static void usage(void){
    printf("CS retro 8bit %s - Czechoslovak 8-bit computers (SDL2)\n"
           "usage: csretro [machine] [-o N] [-s SCALE] [-f] [-k] [-m] [file]\n"
           "  machine : ondra pmd85 mato iq151 tns hc08 (starts it directly)\n"
           "  -o N    : variant (ROM / model / configuration) index\n"
           "  -s N    : window = N x native resolution, 1..6 (default 2), integer only\n"
           "  -f      : fullscreen      -k: on-screen keyboard      -m: no sound\n"
           "  file    : tape / program / disk to load (\":demo\" = built-in demo)\n"
           "data folder: $CSRETRO_DIR or ~/.csretro\n", CR_VERSION);
}

int main(int argc, char **argv){
    const char *h = getenv("CSRETRO_DIR");
    if (h && *h) snprintf(g_home, sizeof(g_home), "%s", h);
    else snprintf(g_home, sizeof(g_home), "%s/.csretro", getenv("HOME") ? getenv("HOME") : ".");
    mkdirs(g_home);
    snprintf(g_cfg, sizeof(g_cfg), "%s/csretro.cfg", g_home);
    snprintf(g_save, sizeof(g_save), "%s/save", g_home);
    cfg_load();

    int direct = -1, opt = -1, full = 0; const char *media = NULL;
    for (int i = 1; i < argc; i++){
        const char *a = argv[i];
        if (!strcmp(a, "-h") || !strcmp(a, "--help")){ usage(); return 0; }
        else if (!strcmp(a, "-o") && i + 1 < argc) opt = atoi(argv[++i]);
        else if (!strcmp(a, "-s") && i + 1 < argc){ g_scale = atoi(argv[++i]); if (g_scale < 1) g_scale = 1; if (g_scale > 6) g_scale = 6; }
        else if (!strcmp(a, "-f")) full = 1;
        else if (!strcmp(a, "-k")) g_kbd_show = 1;
        else if (!strcmp(a, "-m")) g_sound = 0;
        else {
            int m = -1;
            for (int k = 0; k < NMACH; k++) if (!strcasecmp(a, MACH[k]->id)) m = k;
            if (m >= 0) direct = m; else media = a;
        }
    }
    set_machine(direct >= 0 ? direct : g_mi);
    if (opt >= 0 && opt < M->opt_count) g_opt[g_mi] = opt;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) < 0){
        // no sound device (e.g. WSL without WSLg audio) - continue silently
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) < 0){ fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
        g_sound = 0;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    g_win = SDL_CreateWindow("CS retro 8bit", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                             CW_MENU * g_scale / 2, CH_EMU * g_scale / 2, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!g_win){ fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError()); return 1; }
    g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_ACCELERATED);
    if (!g_ren) g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_SOFTWARE);
    if (!g_ren){ fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError()); return 1; }
    g_tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, CW_MAX, CH_EMU + CH_KB);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    for (int i = 0; i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)){ g_pad = SDL_GameControllerOpen(i); break; }
    if (full) toggle_full(); else video_layout();

    if (direct >= 0 || media){ cfg_save(); run_machine(media); if (!g_quit) machine_menu(); }
    if (!g_quit) main_menu();

    cfg_save();
    audio_close();
    if (g_pad) SDL_GameControllerClose(g_pad);
    SDL_DestroyTexture(g_tex); SDL_DestroyRenderer(g_ren); SDL_DestroyWindow(g_win);
    SDL_Quit();
    return 0;
}
