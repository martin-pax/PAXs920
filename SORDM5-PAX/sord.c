// sord.c — PAX S920 frontend pro SORD M5 (jadro sord_core.c, prevod JS emulatoru sordm5 do C).
// Frontend je odvozeny od AI/zx/zx.c (displej, pinpad, dotyk, OTG/BT klavesnice, OSS zvuk, SD karta, menu).
//   _init() = vstupni bod (vola Loader), /dev/fb 320x240 RGB565, /dev/snd/dsp OSS 32000 Hz mono.
//
// Vstupy:
//   - pinpad: smery = joystick 1 (port $37, podle otoceni), 5/0 = fire 1, Zel = RETURN, zluta = SPACE,
//             X = pauza/menu, F = ukazat/schovat klavesnici (na sirku)
//   - dotyk: klavesnice SORD na displeji (5 radku), CTL/FNC/SHF se prilepi do dalsi klavesy
//   - OTG / Bluetooth klavesnice: pismena a znaky = klavesy SORD, Shift = SHIFT, Ctrl = CTRL, Tab/Alt = FUNC,
//             sipky = joystick 1, PravyCtrl/Insert = fire, Esc/F1 = pauza; BT gamepad = joystick + fire
// Obraz: na sirku 256x192 1:1 uprostred s okrajem (barva okraje = VDP R7); na vysku 240x180 + klavesnice.
// Cartridge (.rom/.bin) ve slozce /data/app/MAINAPP/sordm5/ nebo na SD karte ve slozce SORD/.

#define _GNU_SOURCE        // dl_iterate_phdr
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <linux/input.h>   // struct input_event
#include <sys/mman.h>
#include <sys/time.h>
#include <signal.h>
#include <ucontext.h>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/soundcard.h> // OSS /dev/snd/dsp
#include <dlfcn.h>
#include <link.h>

#include "../font8x8_basic.h"
#include "sord_core.h"
typedef uint16_t color_t;      // RGB565 pixel

#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#define BPP           2
#define FB_PATH       "/dev/fb"
#define KEYPAD_PATH   "/dev/keypad"
#define TOUCH_PATH    "/dev/tp"
#ifndef ZX_HOST
#define PRINTER_PATH  "/dev/printer"
#define PRN_OFLAGS    O_WRONLY
#else
#define PRINTER_PATH  "zx_printer.bin"         // test na PC: tisk do souboru
#define PRN_OFLAGS    (O_WRONLY | O_CREAT | O_TRUNC)
#endif


#define SORD_VERSION "v0.02"

#define APP_DIR   "/data/app/MAINAPP"
#define ZX_DIR    APP_DIR "/sordm5"            // cartridge + sord.cfg + stavy
#define SAVE_DIR  ZX_DIR "/save"
#define CFG_PATH  ZX_DIR "/sord.cfg"
#define LOG_PATH  APP_DIR "/sordm5.log"
#define SD_DIR    "/mnt/sdcard"
#define SD_GAMES  SD_DIR "/SORD"               // cartridge na karte - zastupce v ZX_DIR
// ---- scankody PAX pinpadu ----
#define SC_1 2
#define SC_2 3
#define SC_3 4
#define SC_4 5
#define SC_5 6
#define SC_6 7
#define SC_7 8
#define SC_8 9
#define SC_9 10
#define SC_0 11
#define SC_YEL   14    // zluta '<'
#define SC_ENTER 28
#define SC_ALPHA 69
#define SC_FUNC  102
#define SC_ESC   223   // X / cervene zruseni

static inline void FL(void){ fflush(stdout); }

static long now_us(void){
    struct timeval t; gettimeofday(&t, NULL);
    return t.tv_sec * 1000000L + t.tv_usec;
}

// ---- watchdog: po timeoutu / padu vypise program counter a skonci ----
static void watchdog_handler(int sig, siginfo_t *si, void *uc){
    (void)sig; (void)si;
#ifndef ZX_HOST
    ucontext_t *u = (ucontext_t*)uc;
    unsigned long pc = (unsigned long)u->uc_mcontext.arm_pc;
    unsigned long lr = (unsigned long)u->uc_mcontext.arm_lr;
#else
    (void)uc; unsigned long pc = 0, lr = 0;
#endif
    char buf[64]; int n = 0;
    const char msg1[] = "\n[WATCHDOG] ZASEK! pc=0x";
    write(1, msg1, sizeof(msg1)-1);
    for (int i = 28; i >= 0; i -= 4) buf[n++] = "0123456789abcdef"[(pc >> i) & 0xF];
    buf[n++] = ' '; buf[n++]='l'; buf[n++]='r'; buf[n++]='='; buf[n++]='0'; buf[n++]='x';
    for (int i = 28; i >= 0; i -= 4) buf[n++] = "0123456789abcdef"[(lr >> i) & 0xF];
    buf[n++] = '\n';
    write(1, buf, n);
    const char hdr[] = "[WATCHDOG] /proc/self/maps:\n";
    write(1, hdr, sizeof(hdr)-1);
    int mf = open("/proc/self/maps", O_RDONLY);
    if (mf >= 0){
        static char mb[16384]; int r;
        while ((r = read(mf, mb, sizeof(mb))) > 0) write(1, mb, r);
        close(mf);
    }
    _exit(42);
}
static void watchdog_arm(void){
    struct sigaction sa; memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = watchdog_handler;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGALRM, &sa, NULL);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGILL,  &sa, NULL);
    sigaction(SIGBUS,  &sa, NULL);
}

// ================= konfigurace =================
// sord.cfg po radcich: otoceni 0..3 / posledni slozka / zvuk 0|1 / hlasitost 0..200
static int  g_rot = 2;            // 2 = na sirku (obraz 1:1)
static char g_dir[256] = ZX_DIR;
static int  g_sound = 1;
static int  g_volume = 100;

static void cfg_load(void){
    FILE *f = fopen(CFG_PATH, "r");
    if (!f) return;
    char line[256];
    if (fgets(line, sizeof(line), f) && line[0] >= '0' && line[0] <= '3') g_rot = line[0] - '0';
    if (fgets(line, sizeof(line), f)){
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '/') snprintf(g_dir, sizeof(g_dir), "%s", line);
    }
    if (fgets(line, sizeof(line), f)) g_sound = atoi(line) ? 1 : 0;
    if (fgets(line, sizeof(line), f)){ int v = atoi(line); if (v >= 0 && v <= 200) g_volume = v; }
    fclose(f);
}
static void cfg_save(void){
    FILE *f = fopen(CFG_PATH, "w");
    if (!f){ perror("[CFG] save"); return; }
    fprintf(f, "%d\n%s\n%d\n%d\n", g_rot, g_dir, g_sound, g_volume);
    fclose(f);
}

// ================= displej =================
// Vse se kresli do platna g_canvas o rozmeru "virtualni" obrazovky VW x VH (na vysku 240x320)
// a blit_region() ho prenese do fb otocene o g_rot * 90°.
static color_t *g_fb;
static color_t g_canvas[SCREEN_WIDTH * SCREEN_HEIGHT];
#define PORTRAIT (g_rot & 1)
#define VW (PORTRAIT ? SCREEN_HEIGHT : SCREEN_WIDTH)
#define VH (PORTRAIT ? SCREEN_WIDTH : SCREEN_HEIGHT)

static void blit_region(int x0, int y0, int w, int h){
    const int W = SCREEN_WIDTH, H = SCREEN_HEIGHT;
    const int vw = VW;
    for (int vy = y0; vy < y0 + h; vy++){
        const color_t *s = g_canvas + vy * vw + x0;
        int vx = x0;
        color_t *d; int dx;
        switch (g_rot){
            case 0:  d = g_fb + vy * W + vx;                       dx = 1;  break;
            case 1:  d = g_fb + vx * W + (W - 1 - vy);             dx = W;  break;
            case 2:  d = g_fb + (H - 1 - vy) * W + (W - 1 - vx);   dx = -1; break;
            default: d = g_fb + (H - 1 - vx) * W + vy;             dx = -W; break;
        }
        for (int x = 0; x < w; x++, d += dx) *d = s[x];
    }
}
static void canvas_present(void){ blit_region(0, 0, VW, VH); }

// dotyk dava souradnice framebufferu (overeno z puvodniho zxemu) -> virtualni souradnice
static void fb_to_virt(int fx, int fy, int *vx, int *vy){
    const int W = SCREEN_WIDTH, H = SCREEN_HEIGHT;
    switch (g_rot){
        case 0:  *vx = fx;         *vy = fy;         break;
        case 1:  *vx = fy;         *vy = W - 1 - fx; break;
        case 2:  *vx = W - 1 - fx; *vy = H - 1 - fy; break;
        default: *vx = H - 1 - fy; *vy = fx;         break;
    }
}

static inline color_t rgb565(int r, int g, int b){
    return (color_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
#define COL_SEL  rgb565(255,255,0)
#define COL_TXT  rgb565(230,230,230)
#define COL_DIR  rgb565(120,200,255)
#define COL_HELP rgb565(170,170,170)
#define COL_TIT  rgb565(40,40,120)
#define COL_BAR  rgb565(60,60,60)

static void draw_char(int x, int y, char c, color_t col){
    if (c < 32 || c > 127) c = '?';
    const uint8_t *g = font8x8_basic[c - 32];
    int vw = VW, vh = VH;
    for (int ry = 0; ry < 8; ry++)
        for (int rx = 0; rx < 8; rx++)
            if (g[ry] & (1 << rx)){
                int px = x + rx, py = y + ry;
                if (px >= 0 && px < vw && py >= 0 && py < vh) g_canvas[py * vw + px] = col;
            }
}
static void draw_text(int x, int y, const char *s, color_t col, int max){
    for (int n = 0; *s && n < max; s++, n++, x += 8) draw_char(x, y, *s, col);
}
static void fill_rect(int x, int y, int w, int h, color_t col){
    int vw = VW, vh = VH;
    for (int yy = y; yy < y + h; yy++) for (int xx = x; xx < x + w; xx++)
        if (xx >= 0 && xx < vw && yy >= 0 && yy < vh) g_canvas[yy * vw + xx] = col;
}
static void canvas_begin(const char *title){
    memset(g_canvas, 0, sizeof(g_canvas));
    fill_rect(0, 0, VW, 12, COL_TIT);
    draw_text(2, 2, title, COL_SEL, VW / 8 - 1);
}
static void fb_clear(void){ memset(g_fb, 0, SCREEN_WIDTH * SCREEN_HEIGHT * BPP); }


// barvy TMS9918A (stejne jako JS sordm5; tam zapsane jako 0xAABBGGRR)
static color_t g_pal[16];
static void pal_init(void){
    static const uint32_t ABGR[16] = { 0xFF000000, 0xFF000000, 0xFF3BB747, 0xFF6ECC7C, 0xFFE6555D, 0xFFF17680,
        0xFF4B4BED, 0xFFF1C76F, 0xFF4F5AE0, 0xFF6A80F0, 0xFF3FC3C7, 0xFF6FCED3, 0xFF3BAF3B, 0xFFC95BB6,
        0xFFCCCCCC, 0xFFFFFFFF };
    for (int c = 0; c < 16; c++) g_pal[c] = rgb565(ABGR[c] & 255, (ABGR[c] >> 8) & 255, (ABGR[c] >> 16) & 255);
}

// ================= klavesnice SORD (rozlozeni, stav, kresleni) =================
// Matice: porty $30-$36, aktivni 1 (SordKeyboard.js). $30: b0 CTRL, b1 FUNC, b2/b3 SHIFT, b4/b5 fire 1/2,
// b6 SPACE, b7 RETURN. Na displeji 5 radku po 12 sloupcich.
typedef struct { uint8_t row, col, w; char lab[4]; uint8_t port, bit; } SKey;
static const SKey KEYS[] = {
    {0,0,1,"1",1,0},{0,1,1,"2",1,1},{0,2,1,"3",1,2},{0,3,1,"4",1,3},{0,4,1,"5",1,4},{0,5,1,"6",1,5},
    {0,6,1,"7",1,6},{0,7,1,"8",1,7},{0,8,1,"9",5,0},{0,9,1,"0",5,1},{0,10,1,"-",5,2},{0,11,1,"^",5,3},
    {1,0,1,"Q",2,0},{1,1,1,"W",2,1},{1,2,1,"E",2,2},{1,3,1,"R",2,3},{1,4,1,"T",2,4},{1,5,1,"Y",2,5},
    {1,6,1,"U",2,6},{1,7,1,"I",2,7},{1,8,1,"O",6,0},{1,9,1,"P",6,1},{1,10,1,"@",6,2},{1,11,1,"[",6,3},
    {2,0,1,"A",3,0},{2,1,1,"S",3,1},{2,2,1,"D",3,2},{2,3,1,"F",3,3},{2,4,1,"G",3,4},{2,5,1,"H",3,5},
    {2,6,1,"J",3,6},{2,7,1,"K",3,7},{2,8,1,"L",6,4},{2,9,1,";",6,5},{2,10,1,":",6,6},{2,11,1,"]",6,7},
    {3,0,1,"Z",4,0},{3,1,1,"X",4,1},{3,2,1,"C",4,2},{3,3,1,"V",4,3},{3,4,1,"B",4,4},{3,5,1,"N",4,5},
    {3,6,1,"M",4,6},{3,7,1,",",4,7},{3,8,1,".",5,4},{3,9,1,"/",5,5},{3,10,1,"_",5,6},{3,11,1,"\\",5,7},
    {4,0,2,"CTL",0,0},{4,2,2,"FNC",0,1},{4,4,2,"SHF",0,2},{4,6,4,"SPACE",0,6},{4,10,2,"RET",0,7},
};
#define NKEYS ((int)(sizeof(KEYS) / sizeof(KEYS[0])))
#define K_CTL (NKEYS - 5)
#define K_FNC (NKEYS - 4)
#define K_SHF (NKEYS - 3)
#define K_SP  (NKEYS - 2)
#define K_EN  (NKEYS - 1)
static int key_by_label(const char *l){
    for (int i = 0; i < NKEYS; i++) if (!strcmp(KEYS[i].lab, l)) return i;
    return -1;
}

// Zdroje stisku (bitova maska) - klavesa je dole, kdyz ji drzi kterykoli zdroj nebo bezi min. drzeni
#define S_PAD 1
#define S_TP  2
#define S_OTG 4
#define HOLD_FRAMES 4
static uint8_t g_kdown[NKEYS], g_khold[NKEYS];
static uint8_t g_jdown[5], g_jhold[5];       // joystick: 0 vpravo, 1 vlevo, 2 dolu, 3 nahoru, 4 fire
static int g_latch[3];                      // dotyk: prilepene CTL/FNC/SHF
static int g_kbd_show = 0;                  // na sirku: klavesnice vysunuta
static int g_kbd_dirty = 1;
static uint8_t g_kvis[NKEYS];

static void key_press(int i, int src){ if (i < 0) return; g_kdown[i] |= src; g_khold[i] = HOLD_FRAMES; }
static void key_release(int i, int src){ if (i < 0) return; g_kdown[i] &= ~src; }
static void joy_press(int b, int src){ g_jdown[b] |= src; g_jhold[b] = HOLD_FRAMES; }
static void joy_release(int b, int src){ g_jdown[b] &= ~src; }
static void input_clear(void){
    memset(g_kdown, 0, sizeof(g_kdown)); memset(g_khold, 0, sizeof(g_khold));
    memset(g_jdown, 0, sizeof(g_jdown)); memset(g_jhold, 0, sizeof(g_jhold));
    memset(g_latch, 0, sizeof(g_latch));
    g_kbd_dirty = 1;
}

static int kb_visible(void){ return PORTRAIT || g_kbd_show; }
static void kb_rect(int *x, int *y, int *w, int *h){
    if (PORTRAIT){ *x = 0; *y = 196; *w = 240; *h = 124; }
    else         { *x = 0; *y = 120; *w = 320; *h = 120; }
}
static int kb_hit(int vx, int vy){
    int x, y, w, h; kb_rect(&x, &y, &w, &h);
    if (vx < x || vx >= x + w || vy < y || vy >= y + h) return -1;
    int col = (vx - x) * 12 / w, row = (vy - y) * 5 / h;
    for (int i = 0; i < NKEYS; i++)
        if (KEYS[i].row == row && col >= KEYS[i].col && col < KEYS[i].col + KEYS[i].w) return i;
    return -1;
}
static void kb_draw(const uint8_t *state){
    int x0, y0, w, h; kb_rect(&x0, &y0, &w, &h);
    fill_rect(x0, y0, w, h, rgb565(20,20,20));
    for (int i = 0; i < NKEYS; i++){
        const SKey *k = &KEYS[i];
        int x = x0 + k->col * w / 12, y = y0 + k->row * h / 5;
        int kw = x0 + (k->col + k->w) * w / 12 - x, kh = y0 + (k->row + 1) * h / 5 - y;
        int down = state[i];
        int mod = i >= K_CTL;
        color_t bg = down ? rgb565(220,60,60) : mod ? rgb565(70,70,110) : rgb565(55,55,55);
        fill_rect(x + 1, y + 1, kw - 2, kh - 2, bg);
        int len = strlen(k->lab);
        if (len * 8 > kw - 2) len = (kw - 2) / 8;
        draw_text(x + (kw - len * 8) / 2, y + (kh - 8) / 2, k->lab, down ? COL_SEL : COL_TXT, len);
    }
}

// ================= vstupy =================
static int g_kfd = -1, g_tfd = -1;
#define MAX_OTG 8
static int g_ofd[MAX_OTG], g_onum[MAX_OTG], g_notg = 0;
static char g_otg_info[48] = "zadna";
static char g_skip_dev[4][32];              // event nody keypadu a dotyku (nejsou OTG)

static void dev_resolve(const char *link, char *out){
    char t[64]; int n = readlink(link, t, sizeof(t) - 1);
    if (n <= 0){ out[0] = 0; return; }
    t[n] = 0;
    if (t[0] == '/') snprintf(out, 32, "%s", t);
    else snprintf(out, 32, "/dev/%s", t);
}
static void input_open(void){
    g_kfd = open(KEYPAD_PATH, O_RDWR | O_NONBLOCK);
    if (g_kfd < 0) perror("[KBD] open keypad");
    g_tfd = open(TOUCH_PATH, O_RDONLY | O_NONBLOCK);
    if (g_tfd < 0) perror("[TP] open");
    dev_resolve("/dev/keypad", g_skip_dev[0]);
    dev_resolve("/dev/keypad_ped", g_skip_dev[1]);
    dev_resolve("/dev/tp", g_skip_dev[2]);
    dev_resolve("/dev/tp_ped", g_skip_dev[3]);
    printf("[INPUT] keypad=%d tp=%d (skip %s %s %s %s)\n", g_kfd, g_tfd,
           g_skip_dev[0], g_skip_dev[1], g_skip_dev[2], g_skip_dev[3]); FL();
}
// OTG klavesnice: projde /dev/input/event0..15, otevre nove (hotplug); volat obcas
static void otg_scan(void){
    static long last = 0;
    long t = now_us();
    if (last && t - last < 2000000) return;
    last = t;
    int noperm = -1;
    for (int n = 0; n < 16 && g_notg < MAX_OTG; n++){
        char p[32]; snprintf(p, sizeof(p), "/dev/input/event%d", n);
        int skip = 0;
        for (int i = 0; i < 4; i++) if (!strcmp(p, g_skip_dev[i])) skip = 1;
        for (int i = 0; i < g_notg; i++) if (g_onum[i] == n) skip = 1;
        if (n < 4 && !g_skip_dev[0][0]) skip = 1;   // bez symlinku: event0-3 = keypad/tp
        if (skip) continue;
        int fd = open(p, O_RDONLY | O_NONBLOCK);
        if (fd < 0){ if (errno == EACCES) noperm = n; continue; }
        char name[64] = "?";
        ioctl(fd, EVIOCGNAME(sizeof(name)), name);
        printf("[OTG] pripojeno %s \"%s\"\n", p, name); FL();
        g_ofd[g_notg] = fd; g_onum[g_notg] = n; g_notg++;
    }
    if (g_notg) snprintf(g_otg_info, sizeof(g_otg_info), "event%d OK", g_onum[0]);
    else if (noperm >= 0) snprintf(g_otg_info, sizeof(g_otg_info), "event%d bez prav (fixinput)", noperm);
    else snprintf(g_otg_info, sizeof(g_otg_info), "zadna");
}
static void otg_drop(int i){
    printf("[OTG] odpojeno event%d\n", g_onum[i]); FL();
    close(g_ofd[i]);
    g_ofd[i] = g_ofd[g_notg - 1]; g_onum[i] = g_onum[g_notg - 1]; g_notg--;
    memset(g_kdown, 0, sizeof(g_kdown)); memset(g_jdown, 0, sizeof(g_jdown));
}

// Pinpad cislice -> joystick podle otoceni (bity: 1 vpravo, 2 vlevo, 4 dolu, 8 nahoru)
#define JR 1
#define JL 2
#define JD 4
#define JU 8
static int pad_dir(int code){
    static const uint8_t T[4][9] = {   // [rot][cislice 1..9]
        { JU|JR, JR, JD|JR, JU, 0, JD, JU|JL, JL, JD|JL },   // naleato obracene: 4 nahoru, 8 vlevo
        { JU|JL, JU, JU|JR, JL, 0, JR, JD|JL, JD, JD|JR },   // na vysku: 2 nahoru, 4 vlevo
        { JD|JL, JL, JU|JL, JD, 0, JU, JD|JR, JR, JU|JR },   // naleato (Genesis): 6 nahoru, 2 vlevo
        { JU|JL, JU, JU|JR, JL, 0, JR, JD|JL, JD, JD|JR },
    };
    if (code < SC_1 || code > SC_9) return 0;
    return T[g_rot][code - SC_1];
}

// Udalosti pro menu (hrany), fronta
enum { NAV_NONE, NAV_UP, NAV_DOWN, NAV_LEFT, NAV_RIGHT, NAV_OK, NAV_BACK, NAV_ESC, NAV_TAP };
static int g_navq[32], g_navn;
static int g_tap_x, g_tap_y;
static void nav_push(int n){ if (g_navn < 32) g_navq[g_navn++] = n; }
static int g_menu_mode = 1;
static int g_req_menu = 0;                  // ve hre: pozadavek na rychle menu
static int g_req_print = 0;                 // ve hre: pozadavek na tisk obrazovky

static void dir_to_nav(int d){
    if (d & JU) nav_push(NAV_UP);
    else if (d & JD) nav_push(NAV_DOWN);
    else if (d & JL) nav_push(NAV_LEFT);
    else if (d & JR) nav_push(NAV_RIGHT);
}


static void pad_event(int code, int val){
    if (val == 2) return;
    if (g_menu_mode){
        if (val != 1) return;
        if (code == SC_ESC) nav_push(NAV_ESC);
        else if (code == SC_ENTER || code == SC_5) nav_push(NAV_OK);
        else if (code == SC_YEL || code == SC_0) nav_push(NAV_BACK);
        else dir_to_nav(pad_dir(code));
        return;
    }
    int d = pad_dir(code);
    if (d){
        for (int b = 0; b < 4; b++) if (d & (1 << b)){ if (val) joy_press(b, S_PAD); else joy_release(b, S_PAD); }
        return;
    }
    switch (code){
        case SC_5: case SC_0: if (val) joy_press(4, S_PAD); else joy_release(4, S_PAD); break;
        case SC_ENTER: if (val) key_press(K_EN, S_PAD); else key_release(K_EN, S_PAD); break;
        case SC_YEL:   if (val) key_press(K_SP, S_PAD); else key_release(K_SP, S_PAD); break;
        case SC_ESC:   if (val) g_req_menu = 1; break;
        case SC_FUNC:
            if (val && !PORTRAIT){ g_kbd_show = !g_kbd_show; g_kbd_dirty = 1; }
            break;
    }
}

// Linux keycode USB klavesnice -> klavesa SORD (index v KEYS)
static int otg_key(int code){
    static const char row1[] = "QWERTYUIOP";   // KEY_Q=16..KEY_P=25
    static const char row2[] = "ASDFGHJKL";    // KEY_A=30..KEY_L=38
    static const char row3[] = "ZXCVBNM";      // KEY_Z=44..KEY_M=50
    char l[2] = { 0, 0 };
    if (code >= KEY_1 && code <= KEY_9) l[0] = '1' + code - KEY_1;
    else if (code == KEY_0) l[0] = '0';
    else if (code >= KEY_Q && code <= KEY_P) l[0] = row1[code - KEY_Q];
    else if (code >= KEY_A && code <= KEY_L) l[0] = row2[code - KEY_A];
    else if (code >= KEY_Z && code <= KEY_M) l[0] = row3[code - KEY_Z];
    else switch (code){                          // jako SordKeyboard.js (US rozlozeni)
        case KEY_MINUS: l[0] = '-'; break;
        case KEY_EQUAL: l[0] = '^'; break;
        case KEY_LEFTBRACE: l[0] = '@'; break;
        case KEY_RIGHTBRACE: l[0] = '['; break;
        case KEY_SEMICOLON: l[0] = ';'; break;
        case KEY_APOSTROPHE: l[0] = ':'; break;
        case KEY_BACKSLASH: l[0] = ']'; break;
        case KEY_COMMA: l[0] = ','; break;
        case KEY_DOT: l[0] = '.'; break;
        case KEY_SLASH: l[0] = '/'; break;
        case KEY_GRAVE: l[0] = '_'; break;
        case KEY_BACKSPACE: l[0] = '\\'; break;
        case KEY_ENTER: case KEY_KPENTER: return K_EN;
        case KEY_SPACE: return K_SP;
        case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return K_SHF;
        case KEY_LEFTCTRL: return K_CTL;
        case KEY_TAB: case KEY_LEFTALT: case KEY_RIGHTALT: return K_FNC;
        default: return -1;
    }
    return key_by_label(l);
}
static void otg_event(int code, int val){
    if (g_menu_mode){
        if (val == 0) return;
        switch (code){
            case KEY_UP: nav_push(NAV_UP); break;
            case KEY_DOWN: nav_push(NAV_DOWN); break;
            case KEY_LEFT: nav_push(NAV_LEFT); break;
            case KEY_RIGHT: nav_push(NAV_RIGHT); break;
            case KEY_PAGEUP: nav_push(NAV_LEFT); break;
            case KEY_PAGEDOWN: nav_push(NAV_RIGHT); break;
            case KEY_ENTER: case KEY_KPENTER: case KEY_SPACE: nav_push(NAV_OK); break;
            case KEY_BACKSPACE: nav_push(NAV_BACK); break;
            case KEY_ESC: nav_push(NAV_ESC); break;
        }
        return;
    }
    if (val == 2) return;
    int b = -1;
    switch (code){
        case KEY_RIGHT: b = 0; break;
        case KEY_LEFT:  b = 1; break;
        case KEY_DOWN:  b = 2; break;
        case KEY_UP:    b = 3; break;
        case KEY_RIGHTCTRL: case KEY_INSERT: b = 4; break;
        case KEY_ESC: case KEY_F1: if (val) g_req_menu = 1; return;
    }
    if (b >= 0){ if (val) joy_press(b, S_OTG); else joy_release(b, S_OTG); return; }
    int k = otg_key(code);
    if (k >= 0){ if (val) key_press(k, S_OTG); else key_release(k, S_OTG); }
}

// Dotyk: ABS_X/ABS_Y (nebo MT) + BTN_TOUCH, zpracovani pri SYN_REPORT
static int g_tx, g_ty, g_tdown, g_tdown_prev, g_tkey = -1;
static void touch_key(int k){   // prst na klavese k (-1 = nikde)
    if (k == g_tkey) return;
    if (g_tkey >= 0 && g_tkey < K_CTL || g_tkey >= K_SP){
        key_release(g_tkey, S_TP);
        // prilepene modifikatory plati pro tuto klavesu, pak se pusti (drzi jeste min. dobu)
        for (int m = 0; m < 3; m++) if (g_latch[m]){ g_latch[m] = 0; g_khold[K_CTL + m] = HOLD_FRAMES; }
    }
    g_tkey = k;
    if (k >= K_CTL && k <= K_SHF) g_latch[k - K_CTL] = !g_latch[k - K_CTL];
    else if (k >= 0) key_press(k, S_TP);
    g_kbd_dirty = 1;
}
static void touch_sync(void){
    int vx, vy;
    fb_to_virt(g_tx, g_ty, &vx, &vy);
    int press = g_tdown && !g_tdown_prev;
    if (g_menu_mode){
        if (press){ g_tap_x = vx; g_tap_y = vy; nav_push(NAV_TAP); }
    } else if (g_tdown){
        int k = kb_visible() ? kb_hit(vx, vy) : -1;
        if (press && k < 0 && !PORTRAIT){          // na sirku: tuk mimo klavesnici = vysunout/schovat
            g_kbd_show = !g_kbd_show; g_kbd_dirty = 1;
        } else if (press || g_tkey >= 0) touch_key(k);
    } else touch_key(-1);
    g_tdown_prev = g_tdown;
}
static void touch_event(const struct input_event *ev){
    if (ev->type == EV_ABS){
        if (ev->code == ABS_X || ev->code == ABS_MT_POSITION_X) g_tx = ev->value;
        if (ev->code == ABS_Y || ev->code == ABS_MT_POSITION_Y) g_ty = ev->value;
    } else if (ev->type == EV_KEY && ev->code == BTN_TOUCH){
        g_tdown = ev->value ? 1 : 0;
    } else if (ev->type == EV_SYN && ev->code == SYN_REPORT){
        touch_sync();
    }
}

// ---- Bluetooth (BTstack pax_hid_host, /tmp/btinput.state) ----
#include "../btstack/port/pax-h4/btinput.h"
static const uint8_t BT_HID2LINUX[0x68] = {
      0,  0,  0,  0, 30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38,
     50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44,  2,  3,
      4,  5,  6,  7,  8,  9, 10, 11, 28,  1, 14, 15, 57, 12, 13, 26,
     27, 43, 43, 39, 40, 41, 51, 52, 53, 58, 59, 60, 61, 62, 63, 64,
     65, 66, 67, 68, 87, 88, 99, 70,119,110,102,104,111,107,109,106,
    105,108,103, 69, 98, 55, 74, 78, 96, 79, 80, 81, 75, 76, 77, 71,
     72, 73, 82, 83, 86,127,116,117 };
static const uint8_t BT_MOD2LINUX[8] = { 29, 42, 56, 125, 97, 54, 100, 126 };
static btin_reader_t g_bt;
static void bt_key(int u, int down, void *x){
    (void)x;
    int kc = u < 0x68 ? BT_HID2LINUX[u] : (u >= 0xE0 && u <= 0xE7) ? BT_MOD2LINUX[u - 0xE0] : 0;
    if (kc) otg_event(kc, down);
}
// gamepad: smery = sipky (joystick / navigace v menu), tlacitka 1-4 = fire, start = ENTER, select = menu
static void bt_pad(void){
    static unsigned last = 0;
    const btin_state_t *s = g_bt.s;
    unsigned m = 0;
    if (s && (s->connected & BTIN_CONN_JOYSTICK)){
        int h = s->joy_hat, x = s->joy_axis[0], y = s->joy_axis[1];
        if (h == 7 || h == 0 || h == 1 || y < -16000) m |= 1;
        if (h == 3 || h == 4 || h == 5 || y >  16000) m |= 2;
        if (h == 5 || h == 6 || h == 7 || x < -16000) m |= 4;
        if (h == 1 || h == 2 || h == 3 || x >  16000) m |= 8;
        uint32_t b = s->joy_buttons;
        if (b & 0x3F) m |= 16;                                          // fire
        if (b & ((1u << 7) | (1u << 9) | (1u << 11))) m |= 32;          // start
        if (b & ((1u << 6) | (1u << 8) | (1u << 10))) m |= 64;          // select
    }
    unsigned ch = m ^ last; last = m;
    static const int K[7] = { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_RIGHTCTRL, KEY_ENTER, KEY_ESC };
    for (int i = 0; i < 7; i++) if (ch & (1u << i)){
        int code = K[i], v = (m >> i) & 1;
        if (g_menu_mode && code == KEY_RIGHTCTRL) code = KEY_ENTER;      // v menu fire = potvrdit
        otg_event(code, v);
    }
}
static void bt_pump(void){
    static long next = 0;
    if (!g_bt.s){
        struct timeval tv; gettimeofday(&tv, NULL);
        long t = (long)tv.tv_sec;          // sekundy: ms v 32bit long pretekaly (zaporne -> BT se nikdy nepripojil)
        if (t < next) return;
        next = t + 2;
        if (!btin_open(&g_bt)) return;
        printf("[BT] pripojeno k %s\n", BTIN_PATH); FL();
    }
    btin_poll(&g_bt, bt_key, NULL, NULL);
    bt_pad();
}

static void input_pump(void){
    struct input_event ev[16];
    int n;
    bt_pump();
    if (g_kfd >= 0)
        while ((n = read(g_kfd, ev, sizeof(ev))) >= (int)sizeof(ev[0]))
            for (int i = 0; i < n / (int)sizeof(ev[0]); i++)
                if (ev[i].type == EV_KEY && ev[i].value >= 0 && ev[i].value <= 2) pad_event(ev[i].code, ev[i].value);
    if (g_tfd >= 0)
        while ((n = read(g_tfd, ev, sizeof(ev))) >= (int)sizeof(ev[0]))
            for (int i = 0; i < n / (int)sizeof(ev[0]); i++) touch_event(&ev[i]);
    for (int o = 0; o < g_notg; o++){
        while ((n = read(g_ofd[o], ev, sizeof(ev))) >= (int)sizeof(ev[0]))
            for (int i = 0; i < n / (int)sizeof(ev[0]); i++)
                if (ev[i].type == EV_KEY) otg_event(ev[i].code, ev[i].value);
        if (n < 0 && errno != EAGAIN && errno != EINTR){ otg_drop(o); o--; }
    }
    otg_scan();
}
// zahodi cekajici udalosti (ceka, az vstupy 150 ms mlci, max 1 s) a vynuluje stav
static void input_flush(void){
    struct input_event ev[16];
    int quiet = 0;
    for (int t = 0; t < 100 && quiet < 15; t++){
        int got = 0;
        if (g_kfd >= 0) while (read(g_kfd, ev, sizeof(ev)) > 0) got = 1;
        for (int o = 0; o < g_notg; o++) while (read(g_ofd[o], ev, sizeof(ev)) > 0) got = 1;
        if (g_tfd >= 0) while (read(g_tfd, ev, sizeof(ev)) > 0) got = 1;
        quiet = got ? 0 : quiet + 1;
        usleep(10000);
    }
    g_tdown = g_tdown_prev = 0; g_tkey = -1;
    g_navn = 0; g_req_menu = 0; g_req_print = 0;
    input_clear();
}
static int nav_next(void){
    if (!g_navn) return NAV_NONE;
    int n = g_navq[0];
    memmove(g_navq, g_navq + 1, --g_navn * sizeof(int));
    return n;
}


static char g_game[512];        // vlozena cartridge ("" = jen monitor)
// Stav pro jadro: klavesy ze vsech zdroju + prilepene modifikatory + joystick 1 (port $37) a fire 1 ($30 b4)
static void input_apply(void){
    uint8_t rows[7] = { 0 }, vis[NKEYS];
    for (int i = 0; i < NKEYS; i++){
        int on = g_kdown[i] || g_khold[i] > 0 || (i >= K_CTL && i <= K_SHF && g_latch[i - K_CTL]);
        if (g_khold[i] > 0) g_khold[i]--;
        vis[i] = on;
        if (on) rows[KEYS[i].port] |= 1 << KEYS[i].bit;
    }
    int j = 0;
    for (int b = 0; b < 5; b++){
        if (g_jdown[b] || g_jhold[b] > 0) j |= 1 << b;
        if (g_jhold[b] > 0) g_jhold[b]--;
    }
    // SordJoystick.js: b0 vpravo, b1 nahoru, b2 vlevo, b3 dolu
    sord_joy(((j & 1) ? 1 : 0) | ((j & 8) ? 2 : 0) | ((j & 2) ? 4 : 0) | ((j & 4) ? 8 : 0));
    if (j & 16) rows[0] |= 0x10;
    sord_keys(rows);
    if (memcmp(vis, g_kvis, NKEYS)){ memcpy(g_kvis, vis, NKEYS); g_kbd_dirty = 1; }
}

// ================= zvuk: /dev/snd/dsp (OSS) jako GBA/Genesis =================
#define DSP_PATH "/dev/snd/dsp"
#define SND_RATE 32000
static int g_dsp_fd = -1;
static int g_dsp_stalls = 0;
static void audio_open(void){
    int fd = open(DSP_PATH, O_WRONLY);
    if (fd < 0) fd = open("/dev/dsp", O_WRONLY);
    if (fd < 0){ perror("[SND] open dsp"); return; }
    int fmt = AFMT_S16_LE, ch = 1, rate = SND_RATE;
    ioctl(fd, SOUND_PCM_WRITE_BITS,     &fmt);
    ioctl(fd, SOUND_PCM_WRITE_CHANNELS, &ch);
    ioctl(fd, SOUND_PCM_WRITE_RATE,     &rate);
    printf("[SND] dsp fmt=0x%x ch=%d rate=%d\n", fmt, ch, rate); FL();
    g_dsp_fd = fd;
}
static void audio_close(void){
    if (g_dsp_fd >= 0){ close(g_dsp_fd); g_dsp_fd = -1; }
}
// stoji-li DSP > 300 ms, zbytek zahodit a znovu otevrit; podruhe zvuk vypnout (viz gba.c)
#define DSP_STALL_US 300000
static void write_all(const void *buf, int len){
    const char *p = buf;
    long t0 = 0;
    while (len > 0 && g_dsp_fd >= 0){
        int n = write(g_dsp_fd, p, len);
        if (n > 0){ len -= n; p += n; t0 = 0; continue; }
        int e = errno;
        if (n < 0 && e != EINTR && e != EAGAIN){
            printf("[SND] write chyba errno=%d -> zvuk vypnut\n", e); FL();
            audio_close(); return;
        }
        long t = now_us();
        if (!t0) t0 = t;
        else if (t - t0 > DSP_STALL_US){
            printf("[SND] DSP stoji, zasek c. %d\n", ++g_dsp_stalls); FL();
            audio_close();
            if (g_dsp_stalls < 2) audio_open();
            return;
        }
        usleep(500);
    }
}

// 1 snimek = 640 vzorku pri 32 kHz / 50 Hz (sude -> PAX DSP bere nasobky 4 B)
#define SND_FRAME (SND_RATE / 50)
static void audio_frame(void){
    static short buf[SND_FRAME];
    sord_audio(buf, SND_FRAME);
    if (g_dsp_fd < 0) return;
    for (int i = 0; i < SND_FRAME; i++){
        int v = buf[i] * g_volume / 100;
        buf[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    }
    write_all(buf, sizeof(buf));
}

// ================= obraz TMS9918 -> platno =================
static void zx_render(void){
    const uint8_t *v = sord_video();
    color_t bd = g_pal[sord_border()];
    if (PORTRAIT){
        // 240 sloupcu z 256 (kazdy 16. vynechan), radky: 8 okraje, 180 obrazu, 8 okraje
        static int xs[240], ys[180], init = 0;
        if (!init){
            for (int x = 0; x < 240; x++) xs[x] = x * 16 / 15;
            for (int y = 0; y < 180; y++) ys[y] = y * 16 / 15;
            init = 1;
        }
        for (int i = 0; i < 240 * 8; i++){ g_canvas[i] = bd; g_canvas[188 * 240 + i] = bd; }
        for (int y = 0; y < 180; y++){
            const uint8_t *s = v + ys[y] * 256;
            color_t *d = g_canvas + (8 + y) * 240;
            for (int x = 0; x < 240; x++) d[x] = g_pal[s[xs[x]]];
        }
    } else {
        int h = g_kbd_show ? 120 : 240;      // pod vysunutou klavesnici se obraz nekresli
        for (int y = 0; y < h; y++){
            color_t *d = g_canvas + y * 320;
            if (y < 24 || y >= 216){ for (int x = 0; x < 320; x++) d[x] = bd; continue; }
            const uint8_t *s = v + (y - 24) * 256;
            for (int x = 0; x < 32; x++){ d[x] = bd; d[288 + x] = bd; }
            for (int x = 0; x < 256; x++) d[32 + x] = g_pal[s[x]];
        }
    }
}
static void zx_present(void){
    if (kb_visible() && g_kbd_dirty){
        kb_draw(g_kvis);
        g_kbd_dirty = 0;
        int x, y, w, h; kb_rect(&x, &y, &w, &h);
        blit_region(x, y, w, h);
    }
    if (PORTRAIT) blit_region(0, 0, 240, 196);
    else blit_region(0, 0, 320, g_kbd_show ? 120 : 240);
}

// ================= SD karta (jako GBAdev/gba.c) =================
// OsMount z /usr/lib/libosal.so; dlopen/dlsym NEimportujeme (Loader by .so nenacetl),
// adresy najdeme za behu v uz nactene libdl (dl_iterate_phdr + DT_HASH/SYMTAB/STRTAB).
struct dlfind { const char *lib, *sym; void *addr; };
static int dlfind_cb(struct dl_phdr_info *info, size_t size, void *arg){
    (void)size;
    struct dlfind *q = arg;
    if (!info->dlpi_name || !strstr(info->dlpi_name, q->lib)) return 0;
    uintptr_t base = info->dlpi_addr;
    const ElfW(Dyn) *dyn = NULL;
    for (int i = 0; i < info->dlpi_phnum; i++)
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) dyn = (const ElfW(Dyn)*)(base + info->dlpi_phdr[i].p_vaddr);
    if (!dyn) return 0;
    uintptr_t hash = 0, symtab = 0, strtab = 0;
    for (const ElfW(Dyn) *d = dyn; d->d_tag != DT_NULL; d++){
        if (d->d_tag == DT_HASH)   hash   = d->d_un.d_ptr;
        if (d->d_tag == DT_SYMTAB) symtab = d->d_un.d_ptr;
        if (d->d_tag == DT_STRTAB) strtab = d->d_un.d_ptr;
    }
    if (!hash || !symtab || !strtab) return 0;
    if (hash < base) hash += base;
    if (symtab < base) symtab += base;
    if (strtab < base) strtab += base;
    unsigned nsym = ((const uint32_t*)hash)[1];
    const ElfW(Sym) *st = (const ElfW(Sym)*)symtab;
    for (unsigned i = 1; i < nsym; i++)
        if (st[i].st_shndx != SHN_UNDEF && st[i].st_value &&
            !strcmp((const char*)strtab + st[i].st_name, q->sym)){
            q->addr = (void*)(base + st[i].st_value);
            return 1;
        }
    return 0;
}
static void *dl_find(const char *lib, const char *sym){
    struct dlfind q = { lib, sym, NULL };
    dl_iterate_phdr(dlfind_cb, &q);
    return q.addr;
}
static int sd_mounted(void){
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return 0;
    char line[256]; int r = 0;
    while (!r && fgets(line, sizeof(line), f)) r = strstr(line, " " SD_DIR " ") != NULL;
    fclose(f);
    return r;
}
static void sd_mount(void){
    if (!sd_mounted()){
        mkdir(SD_DIR, 0777);
        void *(*p_dlopen)(const char*, int) = (void *(*)(const char*, int))dl_find("libdl", "dlopen");
        void *(*p_dlsym)(void*, const char*) = (void *(*)(void*, const char*))dl_find("libdl", "dlsym");
        if (!p_dlopen || !p_dlsym){ printf("[SD] libdl nenalezena\n"); FL(); return; }
        void *h = p_dlopen("/usr/lib/libosal.so", RTLD_LAZY);
        int (*os_mount)(const char*, const char*, const char*, unsigned long, const void*) =
            h ? (int (*)(const char*, const char*, const char*, unsigned long, const void*))p_dlsym(h, "OsMount") : NULL;
        if (!os_mount){ printf("[SD] OsMount nenalezen\n"); FL(); return; }
        const char *dev = access("/dev/block/mmcblk0p1", F_OK) == 0 ? "/dev/block/mmcblk0p1" : "/dev/block/mmcblk0";
        int r = os_mount(dev, SD_DIR, "vfat", 0, NULL);
        printf("[SD] OsMount %s -> %d\n", dev, r); FL();
    }
    if (!sd_mounted()){ printf("[SD] karta nepripojena\n"); FL(); return; }
    mkdir(SD_GAMES, 0777);
    printf("[SD] karta v %s, hry v %s\n", SD_DIR, SD_GAMES); FL();
}

// ================= prohlizec souboru =================
#define MAX_ENT 512
static struct ent { char name[128]; char isdir; } g_ent[MAX_ENT];
static int g_nent;

static int ent_cmp(const void *a, const void *b){
    const struct ent *x = a, *y = b;
    if (x->isdir != y->isdir) return y->isdir - x->isdir;
    return strcasecmp(x->name, y->name);
}
static int is_zx(const char *n){
    static const char *ext[] = { ".rom", ".bin", ".m5", NULL };
    const char *e = strrchr(n, '.');
    if (!e) return 0;
    for (int i = 0; ext[i]; i++) if (!strcasecmp(e, ext[i])) return 1;
    return 0;
}
static int scan_dir(const char *dir){
    g_nent = 0;
    DIR *d = opendir(dir);
    if (!d) return -1;
    if (strcmp(dir, "/")){ strcpy(g_ent[0].name, ".."); g_ent[0].isdir = 1; g_nent = 1; }
    struct dirent *de;
    while ((de = readdir(d)) && g_nent < MAX_ENT){
        if (de->d_name[0] == '.') continue;
        if (strlen(de->d_name) >= sizeof(g_ent[0].name)) continue;
        char path[512]; struct stat st;
        snprintf(path, sizeof(path), "%s/%s", strcmp(dir, "/") ? dir : "", de->d_name);
        if (stat(path, &st) != 0) continue;
        int isdir = S_ISDIR(st.st_mode);
        if (!isdir && !is_zx(de->d_name)) continue;
        if (isdir && !strcmp(path, SAVE_DIR)) continue;
        strcpy(g_ent[g_nent].name, de->d_name);
        g_ent[g_nent].isdir = isdir;
        g_nent++;
    }
    closedir(d);
    int skip = (g_nent && !strcmp(g_ent[0].name, "..")) ? 1 : 0;
    qsort(g_ent + skip, g_nent - skip, sizeof(g_ent[0]), ent_cmp);
    // ve slozce zx/ hned pod ".." zastupce na kartu (jmeno zacinajici '/' = absolutni cesta)
    if (!strcmp(dir, ZX_DIR) && g_nent < MAX_ENT && access(SD_GAMES, F_OK) == 0){
        memmove(g_ent + skip + 1, g_ent + skip, (g_nent - skip) * sizeof(g_ent[0]));
        strcpy(g_ent[skip].name, SD_GAMES); g_ent[skip].isdir = 1;
        g_nent++;
    }
    // na karte (v jakekoli slozce) zastupce zpet do slozky v pameti PAX
    else if (!strncmp(dir, SD_DIR, strlen(SD_DIR)) && g_nent < MAX_ENT){
        memmove(g_ent + skip + 1, g_ent + skip, (g_nent - skip) * sizeof(g_ent[0]));
        strcpy(g_ent[skip].name, ZX_DIR); g_ent[skip].isdir = 1;
        g_nent++;
    }
    return 0;
}
static void dir_up(char *from, size_t fsz){
    char *sl = strrchr(g_dir, '/');
    if (!sl) return;
    snprintf(from, fsz, "%s", sl + 1);
    if (sl == g_dir) g_dir[1] = 0; else *sl = 0;
}

#define ROW_H 14
// Vybere hru. Vraci 1 a plnou cestu v 'out', nebo 0 = zpet do menu.
static int browse(char *out, size_t osz){
    char from[128] = "";
    if (scan_dir(g_dir) < 0){ strcpy(g_dir, ZX_DIR); if (scan_dir(g_dir) < 0){ strcpy(g_dir, "/"); scan_dir(g_dir); } }
    int cur = 0, top = 0;
    input_flush();
    for (;;){
        int rows = (VH - 28) / ROW_H;
        input_pump();
        int nv, open = 0, back = 0;
        while ((nv = nav_next()) != NAV_NONE){
            if (nv == NAV_ESC) return 0;
            if (!g_nent) continue;
            if (nv == NAV_UP)    cur = (cur + g_nent - 1) % g_nent;
            if (nv == NAV_DOWN)  cur = (cur + 1) % g_nent;
            if (nv == NAV_LEFT)  { cur -= rows; if (cur < 0) cur = 0; }
            if (nv == NAV_RIGHT) { cur += rows; if (cur >= g_nent) cur = g_nent - 1; }
            if (nv == NAV_OK) open = 1;
            if (nv == NAV_BACK) back = 1;
            if (nv == NAV_TAP){
                int r = (g_tap_y - 14) / ROW_H;
                if (g_tap_y >= VH - 12){ back = 1; continue; }     // tuk na spodni radek = zpet
                if (r >= 0 && r < rows && top + r < g_nent){
                    if (top + r == cur) open = 1; else cur = top + r;
                }
            }
        }
        if (open && g_nent && !strcmp(g_ent[cur].name, "..")){ open = 0; back = 1; }
        if (back && strcmp(g_dir, "/")){
            dir_up(from, sizeof(from));
            scan_dir(g_dir);
            cur = 0;
            for (int i = 0; i < g_nent; i++) if (!strcmp(g_ent[i].name, from)){ cur = i; break; }
            top = 0;
        } else if (open && g_nent){
            char path[512];
            if (g_ent[cur].name[0] == '/') snprintf(path, sizeof(path), "%s", g_ent[cur].name);
            else snprintf(path, sizeof(path), "%s/%s", strcmp(g_dir, "/") ? g_dir : "", g_ent[cur].name);
            if (g_ent[cur].isdir){
                if (strlen(path) < sizeof(g_dir) && scan_dir(path) == 0){ strcpy(g_dir, path); cur = top = 0; }
                else scan_dir(g_dir);
            } else {
                snprintf(out, osz, "%s", path);
                cfg_save();
                return 1;
            }
        }

        if (cur < top) top = cur;
        if (cur >= top + rows) top = cur - rows + 1;
        canvas_begin(g_dir);
        int cols = VW / 8 - 2;
        for (int i = 0; i < rows && top + i < g_nent; i++){
            const struct ent *e = &g_ent[top + i];
            int y = 14 + i * ROW_H, sel = (top + i == cur);
            char line[140];
            if (e->name[0] == '/') snprintf(line, sizeof(line), strncmp(e->name, SD_DIR, strlen(SD_DIR)) ? "[PAXfs]" : "[SD karta]");
            else snprintf(line, sizeof(line), e->isdir ? "[%s]" : "%s", e->name);
            if (sel) fill_rect(0, y, VW, ROW_H, COL_BAR);
            draw_text(8, y + 3, line, sel ? COL_SEL : e->isdir ? COL_DIR : COL_TXT, cols);
        }
        if (!g_nent) draw_text(8, 20, "(prazdne)", COL_HELP, 30);
        fill_rect(0, VH - 12, VW, 12, COL_TIT);
        draw_text(2, VH - 10, "5/Zel=otevrit 0=zpet X=menu", COL_HELP, VW / 8);
        canvas_present();
        usleep(20000);
    }
}

// ================= obecne menu (seznam radku) =================
// Vraci index zvoleneho radku (OK/tuk), -1 = X/Esc; *lr = -1/+1 pri sipce vlevo/vpravo na radku.
#define MROW_H 18
static int menu_list(const char *title, const char **rows, int n, int *cur, int *lr, const char **help, int nhelp){
    *lr = 0;
    for (;;){
        input_pump();
        int nv;
        while ((nv = nav_next()) != NAV_NONE){
            if (nv == NAV_ESC) return -1;
            if (nv == NAV_UP)   *cur = (*cur + n - 1) % n;
            if (nv == NAV_DOWN) *cur = (*cur + 1) % n;
            if (nv == NAV_LEFT){ *lr = -1; return *cur; }
            if (nv == NAV_RIGHT){ *lr = 1; return *cur; }
            if (nv == NAV_OK) return *cur;
            if (nv == NAV_BACK) return -1;
            if (nv == NAV_TAP){
                int r = (g_tap_y - 20) / MROW_H;
                if (g_tap_y >= 20 && r >= 0 && r < n){ *cur = r; return r; }
            }
        }
        canvas_begin(title);
        for (int i = 0; i < n; i++){
            int y = 20 + i * MROW_H;
            if (i == *cur){ fill_rect(0, y, VW, MROW_H - 2, COL_BAR); draw_text(4, y + 4, ">", COL_SEL, 1); }
            draw_text(16, y + 4, rows[i], i == *cur ? COL_SEL : COL_TXT, VW / 8 - 2);
        }
        for (int i = 0; i < nhelp; i++)
            draw_text(2, VH - 10 * (nhelp - i), help[i], COL_HELP, VW / 8);
        canvas_present();
        usleep(20000);
    }
}

static const char *ROT_NAME[4] = { "sirka obracene", "vyska+klavesnice", "sirka", "vyska obracene" };
static const int   ROT_NEXT[4] = { 2, 3, 1, 0 };   // sirka -> vyska -> vyska obr. -> sirka obr.
static const int   ROT_PREV[4] = { 3, 2, 0, 1 };

static void show_msg(const char *title, const char *msg){
    canvas_begin(title);
    draw_text(4, 30, msg, COL_SEL, VW / 8 - 1);
    canvas_present();
    sleep(1);
}


static void state_path(const char *game, char *out, size_t osz){
    const char *b = strrchr(game, '/'); b = b ? b + 1 : game;
    if (*b == ':') b++;                                      // vestavena cartridge (":ondra")
    char name[128]; snprintf(name, sizeof(name), "%s", b);
    char *e = strrchr(name, '.'); if (e) *e = 0;
    snprintf(out, osz, "%s/%s.sta", SAVE_DIR, name[0] ? name : "monitor");
}

// ================= HRA =================
// Pauza ve hre. Vraci 1 = pokracovat, 0 = zpet do hlavniho menu.
static int quick_menu(void){
    static int cur = 0;
    g_menu_mode = 1;
    input_flush();
    char sp[600]; state_path(g_game, sp, sizeof(sp));
    int ret = 1;
    for (;;){
        char kb[40], rot[40];
        snprintf(kb, sizeof(kb), "Klavesnice: %s", PORTRAIT ? "(vzdy)" : g_kbd_show ? "schovat" : "ukazat");
        snprintf(rot, sizeof(rot), "Obraz: < %s >", ROT_NAME[g_rot]);
        enum { Q_CONT, Q_ROT, Q_KB, Q_SAVE, Q_LOAD, Q_RESET, Q_QUIT, Q_N };
        const char *rows[Q_N] = { "Pokracovat", rot, kb, "Ulozit stav", "Nahrat stav", "Reset", "Konec hry" };
        const char *help[] = { "X = konec hry" };
        int lr, r = menu_list("PAUZA", rows, Q_N, &cur, &lr, help, 1);
        if (r < 0){ ret = 0; break; }
        if (r == Q_CONT) break;
        if (r == Q_ROT){
            g_rot = lr < 0 ? ROT_PREV[g_rot] : ROT_NEXT[g_rot];
            cfg_save();
            fb_clear();
            input_flush();
            continue;
        }
        if (r == Q_KB){ if (!PORTRAIT) g_kbd_show = !g_kbd_show; break; }
        if (r == Q_SAVE){
            mkdir(SAVE_DIR, 0777);
            int ok = sord_save_state(sp);
            printf("[SORD] ulozit %s -> %d\n", sp, ok); FL();
            show_msg("ULOZENI", ok ? "Stav ulozen" : "Chyba ukladani");
            break;
        }
        if (r == Q_LOAD){
            int ok = access(sp, F_OK) == 0 && sord_load_state(sp);
            printf("[SORD] nahrat %s -> %d\n", sp, ok); FL();
            if (!ok){ show_msg("NAHRANI", "Zadny ulozeny stav"); continue; }
            break;
        }
        if (r == Q_RESET){ sord_reset(); break; }
        if (r == Q_QUIT){ ret = 0; break; }
    }
    input_flush();
    fb_clear();
    g_kbd_dirty = 1;
    return ret;
}

static void run_game(const char *path){
    fb_clear();
    canvas_begin("Nahravam...");
    if (path) draw_text(4, 30, path[0] == ':' ? "Ondra mezi balvany" : strrchr(path, '/') ? strrchr(path, '/') + 1 : path, COL_TXT, VW / 8 - 1);
    canvas_present();

    snprintf(g_game, sizeof(g_game), "%s", path ? path : "");
    int ok = sord_load_cart(path);
    printf("[SORD] cartridge %s -> %d (%d B)\n", path ? path : "(zadna)", ok, sord_cart_size()); FL();
    if (!ok){ show_msg("CHYBA", "Cartridge nelze nacist"); sleep(1); return; }
    fb_clear();
    g_dsp_stalls = 0;
    if (g_sound) audio_open();
    g_menu_mode = 0;
    input_flush();

    const long frame_us = 20000;     // 50 Hz
    long t_next = now_us(), t_stat = t_next;
    int frames = 0;
    for (;;){
        input_pump();
        if (g_req_menu){
            audio_close();
            if (!quick_menu()) break;
            g_menu_mode = 0;
            if (g_sound) audio_open();
            t_next = now_us();
        }
        input_apply();
        alarm(5);
        sord_frame();
        alarm(0);
        zx_render();
        zx_present();
        audio_frame();
        frames++;

        long t = now_us();
        if (t - t_stat >= 5000000){
            printf("[SORD] fps=%.1f otg=%s\n", frames * 1e6 / (t - t_stat), g_otg_info); FL();
            t_stat = t; frames = 0;
        }
        t_next += frame_us;
        if (t_next > t) usleep(t_next - t);
        else if (t - t_next > 100000) t_next = t;
    }
    audio_close();
    g_menu_mode = 1;
    input_flush();
    fb_clear();
}

// Hlavni menu. Vraci 1 = spustit (cesta v out, "" = bez cartridge), 0 = konec.
static int main_menu(char *out, size_t osz){
    static int cur = 0;
    g_menu_mode = 1;
    input_flush();
    for (;;){
        char rot[40], snd[24], vol[32], otg[48];
        snprintf(rot, sizeof(rot), "Obraz: < %s >", ROT_NAME[g_rot]);
        snprintf(snd, sizeof(snd), "Zvuk: < %s >", g_sound ? "ZAP" : "VYP");
        snprintf(vol, sizeof(vol), "Hlasitost: < %d%% >", g_volume);
        snprintf(otg, sizeof(otg), "OTG: %s", g_otg_info);
        const char *rows[] = { "Ondra mezi balvany", "Vybrat cartridge", "Bez cartridge (monitor)", rot, snd, vol, "Konec" };
        const char *help[] = { otg, "Hra: smery joystick, 5/0 fire", "Zel=RETURN zluta=SPACE X=pauza",
                               PORTRAIT ? "Cartridge: sordm5/ nebo SD:/SORD" : "F=klavesnice  SD karta: SORD/" };
        int lr, r = menu_list("SORD M5 " SORD_VERSION, rows, 7, &cur, &lr, help, 4);
        int step = lr < 0 ? -1 : 1;
        if (r < 0 || r == 6){ cfg_save(); return 0; }
        if (r == 0){ snprintf(out, osz, ":ondra"); cfg_save(); return 1; }   // vestavena cartridge
        r--;
        if (r == 0){
            if (browse(out, osz)) return 1;
            fb_clear(); input_flush();
        } else if (r == 1){ out[0] = 0; cfg_save(); return 1; }
        else if (r == 2){ g_rot = lr < 0 ? ROT_PREV[g_rot] : ROT_NEXT[g_rot]; g_kbd_dirty = 1; cfg_save(); fb_clear(); input_flush(); }
        else if (r == 3){ g_sound = !g_sound; cfg_save(); }
        else if (r == 4){
            g_volume += (lr ? step : 1) * 20;
            if (g_volume > 200) g_volume = lr ? 200 : 0;
            if (g_volume < 0) g_volume = 0;
            cfg_save();
        }
    }
}

// Vystup navic do LOG_PATH (tee pres fork), stahne se: client.py ACM0 pull /data/app/MAINAPP/sordm5.log
static void log_open(void){
    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return;
    int pfd[2];
    int con = dup(1);
    if (con < 0 || pipe(pfd) < 0){ dup2(fd, 1); dup2(fd, 2); close(fd); return; }
    pid_t pid = fork();
    if (pid == 0){
        close(pfd[1]);
        char buf[512]; int n;
        while ((n = read(pfd[0], buf, sizeof(buf))) > 0){
            write(con, buf, n);
            write(fd, buf, n);
            fsync(fd);
        }
        _exit(0);
    }
    close(pfd[0]); close(fd); close(con);
    if (pid < 0) return;
    dup2(pfd[1], 1); dup2(pfd[1], 2); close(pfd[1]);
    setvbuf(stdout, NULL, _IOLBF, 0);
}


#ifndef ZX_HOST
void _init(void){
    log_open();
    watchdog_arm();
    printf("\n===== PAX SORD M5 %s =====\n", SORD_VERSION); FL();

    int fb_fd = open(FB_PATH, O_RDWR);
    if (fb_fd < 0){ perror("[FB] open"); return; }
    size_t fbsz = (size_t)SCREEN_WIDTH * SCREEN_HEIGHT * BPP;
    g_fb = mmap(0, fbsz, PROT_READ|PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (g_fb == MAP_FAILED){ perror("[FB] mmap"); close(fb_fd); return; }
    fb_clear();

    mkdir(ZX_DIR, 0777);
    cfg_load();
    pal_init();
    input_open();
    otg_scan();
    sd_mount();
    printf("[CFG] otoceni %d, slozka %s, zvuk %d, hlasitost %d%%\n", g_rot, g_dir, g_sound, g_volume); FL();
    sord_init(SND_RATE);

    char path[512];
    while (main_menu(path, sizeof(path)))
        run_game(path[0] ? path : NULL);

    for (int i = 0; i < g_notg; i++) close(g_ofd[i]);
    if (g_kfd >= 0) close(g_kfd);
    if (g_tfd >= 0) close(g_tfd);
    fb_clear();
    munmap(g_fb, fbsz);
    close(fb_fd);
    printf("[SORD] Konec.\n========================================\n"); FL();
}
int main(void){ _init(); return 0; }

#else
// ---- test na PC: sord_host <cart|-> <otoceni> <snimku> <vystup.ppm> [klavesa_label od do]
int main(int argc, char **argv){
    if (argc < 5){ fprintf(stderr, "pouziti: %s cart|- rot snimku out.ppm [klavesa od do]\n", argv[0]); return 1; }
    g_rot = atoi(argv[2]) & 3;
    int nf = atoi(argv[3]);
    g_fb = calloc(SCREEN_WIDTH * SCREEN_HEIGHT, BPP);
    pal_init();
    sord_init(SND_RATE);
    if (strcmp(argv[1], "-") && !sord_load_cart(argv[1])){ fprintf(stderr, "nelze otevrit %s\n", argv[1]); return 1; }
    g_menu_mode = 0;
    g_kbd_show = !PORTRAIT;
    short snd[SND_FRAME];
    for (int f = 0; f < nf; f++){
        if (argc > 7 && f >= atoi(argv[6]) && f < atoi(argv[7])){
            if (!strcmp(argv[5], "J5")) joy_press(4, S_PAD);
            else if (argv[5][0] == 'J') joy_press(argv[5][1] - '0', S_PAD);
            else key_press(key_by_label(argv[5]), S_OTG);
        } else { memset(g_kdown, 0, sizeof(g_kdown)); memset(g_jdown, 0, sizeof(g_jdown)); }
        input_apply();
        sord_frame();
        zx_render();
        zx_present();
        sord_audio(snd, SND_FRAME);
    }
    if (argc > 8) sord_save_state(argv[8]);
    FILE *f = fopen(argv[4], "wb");
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_WIDTH, SCREEN_HEIGHT);
    for (int i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; i++){
        color_t c = g_fb[i];
        fputc((c >> 8) & 0xF8, f); fputc((c >> 3) & 0xFC, f); fputc((c << 3) & 0xF8, f);
    }
    fclose(f);
    return 0;
}
#endif
