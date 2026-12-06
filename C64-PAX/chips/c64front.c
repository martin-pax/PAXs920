// c64front.c — PAX S920 frontend pro Commodore 64 (jadro floooh/chips, systems/c64.h)
// Milnik 1: OBRAZ. Zvuk zatim vypnuty (SID tika, ale bez vystupu).
//
// Model stejny jako AI/genesis.c a AI/demo.c:
//   _init() = vstupni bod (vola ho Loader), /dev/fb 320x240 RGB565, /dev/keypad vstup.
//   Jadro kresli do sys.fb (504x312, 8bpp index do palety). My vyrizneme cistou
//   plochu C64 320x200 a dame ji na stred naseho 320x240 (bez skalovani).
//
// Jadro je hlavickove C (chips) -> cely emulator se vklada sem pres CHIPS_IMPL.
// Preklad: C (gcc), bez libstdc++; .so se vstupem _init, stejne jako genesis.so.

// ---- jadro chips (jedna prekladova jednotka = implementace) ----
#define NDEBUG                           // vypne assert() (i holé v chips) -> bez __assert_fail
#define CHIPS_IMPL
#include "chips/chips_common.h"
#include "chips/m6502.h"
#include "chips/m6526.h"
#include "chips/m6569.h"
#include "chips/m6581.h"
#include "chips/m6522.h"
#include "chips/kbd.h"
#include "chips/mem.h"
#include "chips/clk.h"
#include "systems/c1530.h"
#include "systems/c1541.h"
#include "systems/c64.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <linux/input.h>   // struct input_event

#include "font8x8_basic.h" // 8x8 ASCII font pro menu (lezi v AI/)

typedef uint16_t color_t;  // RGB565 pixel

// ---- displej ----
#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#define BPP           2
#ifndef FB_PATH
#define FB_PATH       "/dev/fb"
#endif
#define KEYPAD_PATH   "/dev/keypad"
#ifndef DIR_APP
#define DIR_APP       "/data/app/MAINAPP/c64/"
#endif

// ---- C64 cista plocha: 320x200 uvnitr viditelnych 392x272 (ty zacinaji ve fb na 0,0) ----
// Offsety lze doladit podle hosttest screenshotu (musi sedet na stred ramu).
#ifndef CROP_X
#define CROP_X 32   // zmereno z fb: aktivni plocha x:32..351 (320), y:36..235 (200)
#endif
#ifndef CROP_Y
#define CROP_Y 36
#endif
#define C64_W 320
#define C64_H 200
#define FB_STRIDE M6569_FRAMEBUFFER_WIDTH   // 504

// ---- scankody PAX klavesnice (z AI/genesis.c / PMI-80/AI/pax.c) ----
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
#define SC_ENTER 28
#define SC_FUNC  102
#define SC_ALPHA 69
#define SC_BACK  14
#define SC_ESC   223   // cerveny X -> konec

// Ovladani C64 joysticku (port 2) z keypadu. Mapovani odpovida otocenemu displeji
// (stejne jako genesis: 6=nahoru, 4=dolu, 2=vlevo, 8=vpravo), 1 = palba.
#define K_UP    SC_6
#define K_DOWN  SC_4
#define K_LEFT  SC_2
#define K_RIGHT SC_8
#define K_FIRE  SC_1
#define K_RETURN SC_ENTER
#define K_SPACE  SC_0

#define C64_VERSION "v0.1-obraz"

static inline void FL(void){ fflush(stdout); }

// ================= emulator stav (velky -> staticky v BSS) =================
static c64_t g_c64;
static color_t g_pal[256];                              // index 0..15 -> RGB565
static color_t g_frame[SCREEN_WIDTH * SCREEN_HEIGHT];   // nas 320x240 ram

// ---- nacteni souboru do malloc bufferu ----
static uint8_t *load_file(const char *path, int *size_out){
    int fd = open(path, O_RDONLY);
    if (fd < 0){ return NULL; }
    off_t sz = lseek(fd, 0, SEEK_END); lseek(fd, 0, SEEK_SET);
    if (sz <= 0){ close(fd); return NULL; }
    uint8_t *buf = malloc(sz);
    if (!buf){ close(fd); return NULL; }
    int rd = 0, r;
    while (rd < sz && (r = read(fd, buf + rd, sz - rd)) > 0) rd += r;
    close(fd);
    *size_out = rd;
    return buf;
}

// ---- RGB565 z chips palety (RGBA8: bajt0=R, bajt1=G, bajt2=B) ----
static inline color_t rgb565(int r, int g, int b){
    return (color_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
static void build_palette(void){
    chips_range_t p = m6569_palette();
    uint32_t *c = (uint32_t*)p.ptr;
    int n = (int)(p.size / 4);
    for (int i = 0; i < 256; i++){
        uint32_t v = c[i < n ? i : (i & 0x0F)];
        g_pal[i] = rgb565(v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF);
    }
}

// ================= framebuffer + keypad =================
static int kbd_open(void){
    int fd = open(KEYPAD_PATH, O_RDWR | O_NONBLOCK);
    if (fd < 0){ printf("[KBD] open %s selhal (bez klavesnice)\n", KEYPAD_PATH); FL(); return -1; }
    printf("[KBD] open OK fd=%d\n", fd); FL();
    return fd;
}

// Drzeni tlacitek: stisk(val=1)..uvolneni(val=0), min. podrzeni HOLD_FRAMES snimku,
// aby se kratke tuknuti neztratilo. Stejny princip jako genesis.c.
#define HOLD_FRAMES 4
enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_FIRE, B_RETURN, B_SPACE, NBTN };
static const int BTN_SC[NBTN] = { K_UP, K_DOWN, K_LEFT, K_RIGHT, K_FIRE, K_RETURN, K_SPACE };
static int g_down[NBTN], g_hold[NBTN];

static int sc_to_btn(int code){
    for (int i = 0; i < NBTN; i++) if (BTN_SC[i] == code) return i;
    return -1;
}
// vraci 1 pokud byl stisknut cerveny X (konec)
static int kbd_pump(int fd){
    if (fd < 0) return 0;
    struct input_event ev;
    while (read(fd, &ev, sizeof(ev)) == (int)sizeof(ev)){
        if (ev.type != EV_KEY || ev.value < 0 || ev.value > 2) continue;
        if (ev.code == SC_ESC){ if (ev.value == 1) return 1; continue; }
        int b = sc_to_btn(ev.code);
        if (b < 0) continue;
        if (ev.value == 0) g_down[b] = 0;
        else { g_down[b] = 1; g_hold[b] = HOLD_FRAMES; }
    }
    return 0;
}
static void kbd_flush(int fd){
    for (int b = 0; b < NBTN; b++) g_down[b] = g_hold[b] = 0;
    if (fd < 0) return;
    struct input_event ev;
    int quiet = 0;
    for (int t = 0; t < 100 && quiet < 15; t++){
        int got = 0;
        while (read(fd, &ev, sizeof(ev)) == (int)sizeof(ev)) got = 1;
        quiet = got ? 0 : quiet + 1;
        usleep(10000);
    }
}
// sestavi joystick masku + poradi RETURN/SPACE; dekrementuje min. podrzeni
static void apply_input(void){
    int st[NBTN];
    for (int b = 0; b < NBTN; b++){ st[b] = g_down[b] || g_hold[b] > 0; if (g_hold[b] > 0) g_hold[b]--; }
    uint8_t joy = 0;
    if (st[B_UP])    joy |= C64_JOYSTICK_UP;
    if (st[B_DOWN])  joy |= C64_JOYSTICK_DOWN;
    if (st[B_LEFT])  joy |= C64_JOYSTICK_LEFT;
    if (st[B_RIGHT]) joy |= C64_JOYSTICK_RIGHT;
    if (st[B_FIRE])  joy |= C64_JOYSTICK_BTN;
    c64_joystick(&g_c64, 0, joy);   // port 2
    // RETURN / SPACE jako klavesy (edge: drz dokud je tlacitko dole)
    static int pr=0, ps=0;
    if (st[B_RETURN] && !pr) c64_key_down(&g_c64, C64_KEY_RETURN);
    if (!st[B_RETURN] && pr) c64_key_up(&g_c64, C64_KEY_RETURN);
    if (st[B_SPACE] && !ps) c64_key_down(&g_c64, C64_KEY_SPACE);
    if (!st[B_SPACE] && ps) c64_key_up(&g_c64, C64_KEY_SPACE);
    pr = st[B_RETURN]; ps = st[B_SPACE];
}

// ---- otoceny blit 320x240 do framebufferu (180°, jako genesis.c) ----
static void present(color_t *fb){
    for (int i = 0; i < SCREEN_WIDTH*SCREEN_HEIGHT; i++)
        fb[i] = g_frame[(SCREEN_WIDTH*SCREEN_HEIGHT - 1) - i];
}

// ---- vyrez C64 320x200 z sys.fb -> stred g_frame (320x240) ----
static void render_c64(void){
    memset(g_frame, 0, sizeof(g_frame));
    const int yoff = (SCREEN_HEIGHT - C64_H) / 2;   // 20
    const uint8_t *src = g_c64.fb;
    for (int y = 0; y < C64_H; y++){
        const uint8_t *s = src + (CROP_Y + y) * FB_STRIDE + CROP_X;
        color_t *d = g_frame + (yoff + y) * SCREEN_WIDTH;
        for (int x = 0; x < C64_W; x++) d[x] = g_pal[s[x]];
    }
}

// ---- text (font8x8) pro menu ----
static void draw_char(int x, int y, char c, color_t col){
    if (c < 32 || c > 127) c = '?';
    const uint8_t *g = font8x8_basic[(int)c - 32];
    for (int ry = 0; ry < 8; ry++)
        for (int rx = 0; rx < 8; rx++)
            if (g[ry] & (1 << rx)){
                int px = x+rx, py = y+ry;
                if (px>=0 && px<SCREEN_WIDTH && py>=0 && py<SCREEN_HEIGHT) g_frame[py*SCREEN_WIDTH+px] = col;
            }
}
static void draw_text(int x, int y, const char *s, color_t col){
    for (; *s; s++){ draw_char(x, y, *s, col); x += 8; }
}

// ================= ROMy + init =================
static int load_roms(c64_desc_t *desc){
    static uint8_t krom[0x2000], brom[0x2000], crom[0x1000];
    int ks=0, bs=0, cs=0;
    uint8_t *k = load_file(DIR_APP "c64_kernal.bin", &ks);
    uint8_t *b = load_file(DIR_APP "c64_basic.bin",  &bs);
    uint8_t *c = load_file(DIR_APP "c64_char.bin",   &cs);
    if (!k || !b || !c || ks < 0x2000 || bs < 0x2000 || cs < 0x1000){
        printf("[ROM] CHYBA: potrebuji %sc64_kernal.bin(8192) c64_basic.bin(8192) c64_char.bin(4096)\n", DIR_APP);
        printf("[ROM] nacteno: kernal=%d basic=%d char=%d\n", ks, bs, cs); FL();
        free(k); free(b); free(c); return -1;
    }
    memcpy(krom, k, 0x2000); memcpy(brom, b, 0x2000); memcpy(crom, c, 0x1000);
    free(k); free(b); free(c);
    desc->roms.kernal = (chips_range_t){ krom, 0x2000 };
    desc->roms.basic  = (chips_range_t){ brom, 0x2000 };
    desc->roms.chars  = (chips_range_t){ crom, 0x1000 };
    printf("[ROM] OK (kernal/basic/char)\n"); FL();
    return 0;
}

// ---- seznam her: DIR_APP/gameN.prg (N=1..6), nazev = jmeno souboru ----
#define MAX_GAMES 6
static struct { char name[40]; char path[64]; } GAMES[MAX_GAMES];
static int NGAMES = 0;
static void scan_games(void){
    NGAMES = 0;
    for (int i = 1; i <= MAX_GAMES; i++){
        char path[64];
        snprintf(path, sizeof(path), DIR_APP "game%d.prg", i);
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        close(fd);
        strcpy(GAMES[NGAMES].path, path);
        snprintf(GAMES[NGAMES].name, 40, "Hra %d (game%d.prg)", i, i);
        printf("[C64] nalezena %s\n", path); FL();
        NGAMES++;
    }
}

// nahraje .prg a spusti (BASIC prg na $0801 -> RUN)
static void load_prg_and_run(const char *path){
    int sz = 0;
    uint8_t *d = load_file(path, &sz);
    if (!d || sz < 2){ printf("[C64] prg nenacten: %s\n", path); FL(); if(d) free(d); return; }
    uint16_t start = d[0] | (d[1] << 8);
    if (c64_quickload(&g_c64, (chips_range_t){ d, (size_t)sz })){
        printf("[C64] nahrano %s (%d B, start $%04X)\n", path, sz, start); FL();
        if (start == 0x0801) c64_basic_run(&g_c64);     // BASIC autostart
        else c64_basic_syscall(&g_c64, start);          // ML: SYS start
    }
    free(d);
}

// ================= hlavni smycka emulace =================
// Bezi dokud hrac nestiskne cerveny X. 50 Hz (PAL), 20 ms/snimek.
static void run_emulation(color_t *fb, int kfd){
    kbd_flush(kfd);
    long acc_work = 0; int nframes = 0;      // mereni rychlosti
    for (;;){
        struct timeval t0; gettimeofday(&t0, NULL);
        if (kbd_pump(kfd)){ printf("[C64] X -> konec\n"); FL(); break; }
        apply_input();
        c64_exec(&g_c64, 20000);     // 20 ms emulovaneho casu
        render_c64();
        present(fb);
        struct timeval t1; gettimeofday(&t1, NULL);
        long work = (t1.tv_sec-t0.tv_sec)*1000000L + (t1.tv_usec-t0.tv_usec);
        // kazdych 100 snimku vypis prumernou zatez a efektivni rychlost
        acc_work += work;
        if (++nframes >= 100){
            long avg = acc_work / nframes;        // us na snimek (prace bez pauzy)
            // 20000 us = realny cas 1 snimku -> rychlost % = 20000/avg*100
            printf("[PERF] prace %ld.%ld ms/snimek  ~%ld%% realne rychlosti%s\n",
                   avg/1000, (avg%1000)/100, 20000*100/(avg>0?avg:1),
                   avg <= 20000 ? " (plna rychlost)" : " (POMALE)"); FL();
            acc_work = 0; nframes = 0;
        }
        if (work < 20000) usleep(20000 - work);
    }
}

#ifdef C64_HOSTTEST
// nativni test: dump g_frame do PPM (bez rotace, at je obraz "spravne")
static void dump_ppm(const char *path){
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_WIDTH, SCREEN_HEIGHT);
    for (int i = 0; i < SCREEN_WIDTH*SCREEN_HEIGHT; i++){
        color_t c = g_frame[i];
        unsigned char rgb[3] = {
            (unsigned char)(((c >> 11) & 0x1F) << 3),
            (unsigned char)(((c >> 5)  & 0x3F) << 2),
            (unsigned char)(( c        & 0x1F) << 3) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    printf("[TEST] -> %s\n", path); FL();
}
#endif

void _init(void){
    printf("\n===== PAX C64 (chips) %s =====\n", C64_VERSION); FL();

#ifdef C64_HOSTTEST
    int fb_fd = open(FB_PATH, O_RDWR | O_CREAT, 0666);
    if (fb_fd >= 0) ftruncate(fb_fd, (off_t)SCREEN_WIDTH*SCREEN_HEIGHT*BPP);
#else
    int fb_fd = open(FB_PATH, O_RDWR);
#endif
    if (fb_fd < 0){ perror("[FB] open"); return; }
    size_t fbsz = (size_t)SCREEN_WIDTH * SCREEN_HEIGHT * BPP;
    color_t *fb = mmap(0, fbsz, PROT_READ|PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb == MAP_FAILED){ perror("[FB] mmap"); close(fb_fd); return; }

    int kfd = kbd_open();

    c64_desc_t desc; memset(&desc, 0, sizeof(desc));
    desc.joystick_type = C64_JOYSTICKTYPE_DIGITAL_2;
    if (load_roms(&desc) != 0){ munmap(fb, fbsz); close(fb_fd); return; }

    build_palette();
    c64_init(&g_c64, &desc);
    printf("[C64] init OK, frekvence %d Hz\n", C64_FREQUENCY); FL();

#ifdef C64_HOSTTEST
    // nechame nabehnout kernal (READY.), pripadne nahrajeme hru z makra
    for (int f = 0; f < 90; f++){ c64_exec(&g_c64, 20000); }  // ~1.8 s = cold start
#ifdef C64_HOSTTEST_PRG
    load_prg_and_run(C64_HOSTTEST_PRG);
#endif
    for (int f = 0; f < C64_HOSTTEST * 50; f++){ c64_exec(&g_c64, 20000); apply_input(); }
    render_c64(); present(fb);
    dump_ppm("hosttest.ppm");
    // ladici dump celeho fb (504x312) pro nastaveni CROP_X/CROP_Y
    if (getenv("C64_DUMP_FULL")){
        FILE *f = fopen("hosttest_full.ppm", "wb");
        if (f){
            fprintf(f, "P6\n%d %d\n255\n", FB_STRIDE, M6569_FRAMEBUFFER_HEIGHT);
            for (int i = 0; i < FB_STRIDE*M6569_FRAMEBUFFER_HEIGHT; i++){
                color_t c = g_pal[g_c64.fb[i]];
                unsigned char rgb[3] = { (unsigned char)(((c>>11)&0x1F)<<3),
                    (unsigned char)(((c>>5)&0x3F)<<2), (unsigned char)((c&0x1F)<<3) };
                fwrite(rgb, 1, 3, f);
            }
            fclose(f); printf("[TEST] -> hosttest_full.ppm (%dx%d)\n", FB_STRIDE, M6569_FRAMEBUFFER_HEIGHT); FL();
        }
    }
#else
    scan_games();
    // Milnik 1: zadne menu – rovnou bootneme a (pokud existuje) spustime game1.
    if (NGAMES > 0){
        printf("[C64] spoustim %s\n", GAMES[0].path); FL();
        for (int f = 0; f < 90; f++) c64_exec(&g_c64, 20000);  // cold start
        load_prg_and_run(GAMES[0].path);
    }
    run_emulation(fb, kfd);
#endif

    c64_discard(&g_c64);
    munmap(fb, fbsz);
    close(fb_fd);
    if (kfd >= 0) close(kfd);
    printf("========================================\n"); FL();
}

int main(void){ _init(); return 0; }
