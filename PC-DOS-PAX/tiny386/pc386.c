// pc386.c — PAX S920 frontend pro tiny386 (PC 386/486, VGA, IDE, SB16/AdLib, PS/2 mys, LPT1)
// Cil: DOS + Windows 3.1. Model stejny jako AI/genesis.c / AI/zx/zx.c:
//   _init() = vstupni bod (vola Loader), /dev/fb 320x240 RGB565, /dev/snd/dsp OSS 32000 Hz mono.
//
// Obraz: vga.c kresli bez zmenseni do g_vga 640x480. Zobrazeni:
//   CELY = 640x480 zmenseno (prumer 2x2) na 320x240 (na vysku 240x180),
//   ZOOM = vyrez 1:1, vyrez se posouva s mysi (mys je uprostred, jako Basilisk).
// Otoceni displeje 0..3 (jako ZX emulator), na vysku je pod obrazem touchpad / klavesnice.
//
// Vstupy (vsechny naraz):
//   pinpad  : profily klaves (PAX klavesa -> PC scankod / akce mysi), smery se toci s displejem;
//             cervene X = pauza/menu, FUNC = klavesnice na obrazovce (OSK)
//   dotyk   : mys (touchpad nebo primo na bod), tuk = leve tlacitko, dlouhy stisk = prave,
//             tuk + hned tah = tazeni s drzenym levym; na OSK = klavesy
//   OTG     : USB klavesnice (Linux keycody jdou primo do PS/2), F12 = pauza; USB mys
// Tiskarna: LPT1 -> tiskarna PAXu (text 48 znaku/radek), v pauze tisk obrazovky.

#define _GNU_SOURCE            // dl_iterate_phdr
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <link.h>
#include <dlfcn.h>
#include <linux/input.h>       // struct input_event
#include <sys/soundcard.h>     // OSS /dev/snd/dsp
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/vfs.h>           // statfs (na PAXu neni df)
#include <signal.h>
#include <ucontext.h>

#include "pc.h"
#include "font8x8_basic.h"
#include "font4x8.h"          // font 4x8 z XT emulatoru (80 sloupcu na 320 px)

#define PC_VERSION "v0.4"

typedef uint16_t color_t;

// ---- displej / zarizeni ----
#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#define VGA_W         640              // vga.c kresli bez zmenseni
#define VGA_H         480
#ifndef FB_PATH                        // PC_HOSTTEST build si cesty prepisuje
#define FB_PATH       "/dev/fb"
#endif
#define KEYPAD_PATH   "/dev/keypad"
#define TOUCH_PATH    "/dev/tp"
#ifndef DSP_PATH
#define DSP_PATH      "/dev/snd/dsp"
#endif
#ifndef PRINTER_PATH
#define PRINTER_PATH  "/dev/printer"
#endif
#define SND_RATE      32000            // PAX DSP
#define FRAME_US      125000           // vga_refresh max ~8x/s: stoji ~64 ms, jinak emulaci zbyde jen 17 % CPU

// ---- soubory na PAXu ----
#ifndef DIR_APP
#define DIR_APP   "/data/app/MAINAPP/pc386/"
#define PC_HOME   "/data/app/MAINAPP/pc386"         // zastupce [PAXfs] na karte
#endif
#define BIOS_PATH DIR_APP "bios.bin"       // SeaBIOS z tiny386 release
#define VROM_PATH DIR_APP "vgabios.bin"
#define CFG_PATH  DIR_APP "pc386.cfg"
#define FS_PATH   "/data"                  // volne misto (statfs)
#define XT_DIR    "/data/app/MAINAPP"      // obrazy XT emulatoru (fd.img ...)
#define SD_DIR    "/mnt/sdcard"
#define SD_PC     SD_DIR "/PC"             // obrazy na karte

// ---- scankody PAX klavesnice ----
#define SC_1     2
#define SC_5     6
#define SC_9     10
#define SC_0     11
#define SC_ENTER 28
#define SC_BACK  14    // zluta '<'
#define SC_ALPHA 69
#define SC_FUNC  102   // OSK
#define SC_ESC   223   // cervene X -> pauza

static inline void FL(void){ fflush(stdout); }

// cas pro jadro; behem pauzy (menu) cas "stoji", aby casovace po navratu nedohanely
static uint64_t g_paused_us = 0;
static uint64_t now_us(void){ struct timeval tv; gettimeofday(&tv, NULL); return (uint64_t)tv.tv_sec * 1000000 + tv.tv_usec; }
static uint64_t now_ms(void){ return now_us() / 1000; }

// misc.c vola atexit z libc_nonshared.a, ten chce __dso_handle; -nostartfiles ho nedoda
#ifndef PC_HOSTTEST
void *__dso_handle = 0;
// stat() bez GLIBC_2.33 (PAX ma glibc 2.15): primo __xstat@GLIBC_2.4 (jako GBAdev/gba_compat.c)
extern int __xstat_24(int ver, const char *path, struct stat *buf);
__asm__(".symver __xstat_24, __xstat@GLIBC_2.4");
int stat(const char *path, struct stat *buf){ return __xstat_24(3, path, buf); }
#endif

// tiny386 (pc.c, upraveno pro PAX)
extern int pc_audio_rate;
extern void (*pc_lpt_putc)(uint8_t c);

// ================= platformni funkce, ktere tiny386 vyzaduje (pc.h) =================
// Cas pro jadro. Rezim "adaptive": sleduje skutecny cas, ale za jeden pc_step (10240 instrukci)
// postoupi nejvys o VCLOCK_CAP_US (= PC se 4 MIPS). Kdyz PAX nestiha (hra ~1 MIPS), cas PC
// zpomali misto zahlceni prerusenimi casovace -> DOS "Internal stack overflow, System halted".
#define VCLOCK_CAP_US 2560
static uint64_t g_vclock = 0, g_vreal = 0;
static int g_vclock_on = 1;
uint32_t get_uticks(void){
    uint64_t t = now_us();
    if (!g_vclock_on) return (uint32_t)(t - g_paused_us);
    if (!g_vreal) g_vreal = t;
    uint64_t d = t - g_vreal;
    if (d > VCLOCK_CAP_US) d = VCLOCK_CAP_US;
    return (uint32_t)(g_vclock + d);
}
static void vclock_step(void){
    uint64_t t = now_us();
    if (!g_vreal) g_vreal = t;
    uint64_t d = t - g_vreal;
    if (d > VCLOCK_CAP_US) d = VCLOCK_CAP_US;
    g_vclock += d; g_vreal = t;
}
void *pcmalloc(long size){ return calloc(1, size); }
void *bigmalloc(size_t size){
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED){ printf("[PC] bigmalloc %u selhal\n", (unsigned)size); FL(); return NULL; }
    return p;
}
int load_rom(void *phys_mem, const char *file, uword addr, int backward){
    int fd = open(file, O_RDONLY);
    if (fd < 0){ printf("[ROM] %s chybi\n", file); FL(); return 0; }
    int len = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    char *dst = (char *)phys_mem + (backward ? addr - len : addr);
    int done = 0;
    while (done < len){ int r = read(fd, dst + done, len - done); if (r <= 0) break; done += r; }
    close(fd);
    printf("[ROM] %s %d B\n", file, len); FL();
    return len;
}

// ================= PC klavesy (XT set 1), akce mysi a rozlozeni OSK =================
// 0xF0..0xF9 nejsou scankody, ale akce mysi (pouzitelne v profilech klaves i v OSK)
enum { MS_UP = 0xF0, MS_DOWN, MS_LEFT, MS_RIGHT, MS_UL, MS_UR, MS_DL, MS_DR, MS_LB, MS_RB };
static int is_mouse(uint8_t sc){ return sc >= MS_UP && sc <= MS_RB; }

typedef struct { const char *label; uint8_t sc; } PcKey;
#define OSK_ROWS 8
#define OSK_COLS 12
static const PcKey OSK[OSK_ROWS][OSK_COLS] = {
    { {"Esc",0x01},{"F1",0x3B},{"F2",0x3C},{"F3",0x3D},{"F4",0x3E},{"F5",0x3F},{"F6",0x40},{"F7",0x41},{"F8",0x42},{"F9",0x43},{"F10",0x44},{"Del",0x53} },
    { {"1",0x02},{"2",0x03},{"3",0x04},{"4",0x05},{"5",0x06},{"6",0x07},{"7",0x08},{"8",0x09},{"9",0x0A},{"0",0x0B},{"-",0x0C},{"=",0x0D} },
    { {"Q",0x10},{"W",0x11},{"E",0x12},{"R",0x13},{"T",0x14},{"Y",0x15},{"U",0x16},{"I",0x17},{"O",0x18},{"P",0x19},{"[",0x1A},{"]",0x1B} },
    { {"A",0x1E},{"S",0x1F},{"D",0x20},{"F",0x21},{"G",0x22},{"H",0x23},{"J",0x24},{"K",0x25},{"L",0x26},{";",0x27},{"'",0x28},{"Ent",0x1C} },
    { {"Z",0x2C},{"X",0x2D},{"C",0x2E},{"V",0x2F},{"B",0x30},{"N",0x31},{"M",0x32},{",",0x33},{".",0x34},{"/",0x35},{"\\",0x2B},{"Bks",0x0E} },
    { {"Shf",0x2A},{"Ctl",0x1D},{"Alt",0x38},{"Spc",0x39},{"Tab",0x0F},{"`",0x29},{"Cap",0x3A},{"Ins",0x52},{"Hom",0x47},{"End",0x4F},{"PgU",0x49},{"PgD",0x51} },
    { {"Up",0x48},{"Dn",0x50},{"Lf",0x4B},{"Rt",0x4D},{"Num",0x45},{"Scr",0x46},{"*",0x37},{"K-",0x4A},{"K+",0x4E},{"K5",0x4C},{"RSh",0x36},{"F11",0x57} },
    { {"M^",MS_UP},{"Mv",MS_DOWN},{"M<",MS_LEFT},{"M>",MS_RIGHT},{"M^<",MS_UL},{"M^>",MS_UR},{"Mv<",MS_DL},{"Mv>",MS_DR},{"LB",MS_LB},{"RB",MS_RB},{"F12",0x58},{"-",0} },
};
static const char *pc_key_name(uint8_t sc){
    if (!sc) return "-";
    for (int r = 0; r < OSK_ROWS; r++)
        for (int c = 0; c < OSK_COLS; c++)
            if (OSK[r][c].sc == sc) return OSK[r][c].label;
    return "?";
}
static int is_modifier(uint8_t sc){ return sc == 0x2A || sc == 0x36 || sc == 0x1D || sc == 0x38; }

// ================= konfigurace =================
// PAX klavesy, ktere lze mapovat (FUNC a X jsou pevne)
enum { PK_1, PK_2, PK_3, PK_4, PK_5, PK_6, PK_7, PK_8, PK_9, PK_0, PK_ENTER, PK_BACK, PK_ALPHA, NPK };
static const int   PK_CODE[NPK] = { 2,3,4,5,6,7,8,9,10, SC_0, SC_ENTER, SC_BACK, SC_ALPHA };
static const char *PK_NAME[NPK] = { "1","2","3","4","5","6","7","8","9","0","Green","<","Alpha" };
static int pk_index(int code){ for (int i = 0; i < NPK; i++) if (PK_CODE[i] == code) return i; return -1; }

#define NPROF 4
#define CFG_MAGIC_OLD 0x50433331   // "PC31" (v0.1)
#define CFG_MAGIC     0x50433332   // "PC32"
enum { SND_OFF, SND_SPK, SND_ADLIB, SND_SB, SND_ALL, NSND };
static const char *SND_NAME[NSND] = { "OFF", "PC speaker", "spk+AdLib", "spk+SB16", "all" };
static const int MEM_MB[] = { 2, 4, 6, 8, 12, 16 };
#define NMEM (int)(sizeof(MEM_MB) / sizeof(MEM_MB[0]))
enum { VIEW_FIT, VIEW_ZOOM };
enum { TOUCH_PAD, TOUCH_ABS };
enum { PRN_AUTO, PRN_ROT, PRN_FIT, PRN_TEXT, NPRN };
static const char *PRN_NAME[NPRN] = { "auto", "Epson rotated", "Epson fit", "text 48 col" };
#define PATHLEN 192

static struct {
    int magic;
    char name[NPROF][12];
    uint8_t map[NPROF][NPK];    // PAX klavesa -> PC scankod / akce mysi
    int profile;
    char imgA[PATHLEN], imgC[PATHLEN], imgD[PATHLEN];   // plne cesty ("" = zadny), D: = CD-ROM
    int sound;                  // SND_*
    int volume;                 // 0..200 %
    int cpu_gen;                // 3 = 386, 4 = 486
    int mem;                    // index do MEM_MB
    int rot;                    // otoceni displeje 0..3 (2 = naleato, puvodni)
    int view;                   // VIEW_*
    int touch;                  // TOUCH_*
    int rate;                   // 22050 / 44100
    char dir[PATHLEN];          // posledni slozka prohlizece
    int prn;                    // PRN_* (rezim tiskarny)
    int realtime;               // 1 = cas PC = skutecny cas (bez zpomaleni)
} g_cfg;

// stara konfigurace v0.1 (profily klaves se prevezmou)
typedef struct {
    int magic; char name[NPROF][12]; uint8_t map[NPROF][NPK]; int profile;
    char imgA[48], imgC[48]; int sound, volume, cpu_gen, mem;
} OldCfg;

// vychozi profily (vztazene k otoceni 2: 6 nahoru, 4 dolu, 2 vlevo, 8 vpravo; uhlopricky 3 9 1 7)
static const uint8_t PROF_DEFAULT[NPROF][NPK] = {
    // Mys (Windows): 6/4/2/8 + uhlopricky pohyb, 5 = leve, 0 = prave, Zel=Enter, <=Bks, Alpha=Esc
    { MS_DL,MS_LEFT,MS_UL,MS_DOWN,MS_LB,MS_UP,MS_DR,MS_RIGHT,MS_UR,MS_RB, 0x1C,0x0E,0x01 },
    // DOS: cisla pisou cisla, Zel=Enter, <=Backspace, Alpha=Esc
    { 0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B, 0x1C,0x0E,0x01 },
    // Hra (sipky): 6^ 4v 2< 8>, 5=Mezernik, 1=Ctrl, 3=Alt, 7=Enter, 9=Y, 0=N, Alpha=Esc
    { 0x1D,0x4B,0x38,0x50,0x39,0x48,0x1C,0x4D,0x15,0x31, 0x1C,0x0E,0x01 },
    // Windows klavesy: 6/4 sipky nahoru/dolu, 2/8 vlevo/vpravo, 5=Enter, 1=Alt, 3=Tab, 7=F4, 9=Ctrl, 0=Esc
    { 0x38,0x4B,0x0F,0x50,0x1C,0x48,0x3E,0x4D,0x1D,0x01, 0x1C,0x0E,0x01 },
};
static const char *PROF_NAME_DEFAULT[NPROF] = { "Mouse", "DOS", "Arrows", "WinKeys" };
// profily, ve kterych cislice znamenaji smery (otaceji se s displejem); DOS pise cisla
static int prof_rotates(int p){ return p != 1; }

static void cfg_profile_default(int p){
    memcpy(g_cfg.map[p], PROF_DEFAULT[p], NPK);
    snprintf(g_cfg.name[p], sizeof(g_cfg.name[p]), "%s", PROF_NAME_DEFAULT[p]);
}
static void cfg_defaults(void){
    memset(&g_cfg, 0, sizeof(g_cfg));
    g_cfg.magic = CFG_MAGIC;
    for (int p = 0; p < NPROF; p++) cfg_profile_default(p);
    snprintf(g_cfg.imgC, PATHLEN, "%swin31.img", DIR_APP);
    g_cfg.sound = SND_SPK;
    g_cfg.volume = 100;
    g_cfg.cpu_gen = 3;
    g_cfg.mem = 1;              // 4 MB
    g_cfg.rot = 2;
    g_cfg.view = VIEW_FIT;
    g_cfg.touch = TOUCH_PAD;
    g_cfg.rate = 22050;
    snprintf(g_cfg.dir, PATHLEN, "%s", DIR_APP);
    g_cfg.dir[strlen(g_cfg.dir) - 1] = 0;          // bez koncoveho '/'
}
static void cfg_load(void){
    cfg_defaults();
    int fd = open(CFG_PATH, O_RDONLY);
    if (fd < 0) return;
    static char buf[sizeof(g_cfg) + 64];
    int rd = read(fd, buf, sizeof(buf));
    close(fd);
    __typeof__(g_cfg) c;
    OldCfg o;
    if (rd == (int)sizeof(c) && ((int *)buf)[0] == CFG_MAGIC){
        memcpy(&c, buf, sizeof(c));
        if (c.profile >= 0 && c.profile < NPROF && c.mem >= 0 && c.mem < NMEM && c.sound >= 0 && c.sound < NSND){
            g_cfg = c;
            g_cfg.imgA[PATHLEN-1] = g_cfg.imgC[PATHLEN-1] = g_cfg.imgD[PATHLEN-1] = g_cfg.dir[PATHLEN-1] = 0;
            g_cfg.rot &= 3;
            if (g_cfg.prn < 0 || g_cfg.prn >= NPRN) g_cfg.prn = PRN_AUTO;
            if (g_cfg.rate != 44100) g_cfg.rate = 22050;
            printf("[CFG] nacteno %s\n", CFG_PATH); FL();
        }
    } else if (rd == (int)sizeof(o) && ((int *)buf)[0] == CFG_MAGIC_OLD){
        memcpy(&o, buf, sizeof(o));                  // v0.1: profily + nastaveni, obrazy -> plne cesty
        memcpy(g_cfg.name, o.name, sizeof(o.name));
        memcpy(g_cfg.map, o.map, sizeof(o.map));
        if (o.profile >= 0 && o.profile < NPROF) g_cfg.profile = o.profile;
        o.imgA[47] = o.imgC[47] = 0;
        if (o.imgA[0]) snprintf(g_cfg.imgA, PATHLEN, "%s%s", DIR_APP, o.imgA);
        g_cfg.imgC[0] = 0;
        if (o.imgC[0]) snprintf(g_cfg.imgC, PATHLEN, "%s%s", DIR_APP, o.imgC);
        g_cfg.sound = o.sound == 2 ? SND_ALL : o.sound == 0 ? SND_OFF : SND_SPK;
        if (o.volume >= 0 && o.volume <= 200) g_cfg.volume = o.volume;
        g_cfg.cpu_gen = o.cpu_gen == 4 ? 4 : 3;
        if (o.mem >= 0 && o.mem < NMEM) g_cfg.mem = o.mem;
        printf("[CFG] prevedeno z v0.1\n"); FL();
    }
}
static void cfg_save(void){
    int fd = open(CFG_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0){ perror("[CFG] save"); return; }
    write(fd, &g_cfg, sizeof(g_cfg));
    close(fd);
}

// volne misto na /data v MB (na PAXu neni df)
static int g_free_mb = -1;
static void check_free_space(void){
    struct statfs sf;
    if (statfs(FS_PATH, &sf) == 0) g_free_mb = (int)((unsigned long long)sf.f_bavail * sf.f_bsize >> 20);
}
static const char *base_name(const char *p){ const char *s = strrchr(p, '/'); return s ? s + 1 : p; }

// ================= displej: platno ve virtualnich souradnicich + otoceni =================
static color_t *g_fb = NULL;
static color_t g_canvas[SCREEN_WIDTH * SCREEN_HEIGHT];
#define PORTRAIT (g_cfg.rot & 1)
#define VW (PORTRAIT ? SCREEN_HEIGHT : SCREEN_WIDTH)
#define VH (PORTRAIT ? SCREEN_WIDTH : SCREEN_HEIGHT)

static void blit_region(int x0, int y0, int w, int h){
    const int W = SCREEN_WIDTH, H = SCREEN_HEIGHT;
    const int vw = VW;
    for (int vy = y0; vy < y0 + h; vy++){
        const color_t *s = g_canvas + vy * vw + x0;
        int vx = x0;
        color_t *d; int dx;
        switch (g_cfg.rot){
            case 0:  d = g_fb + vy * W + vx;                       dx = 1;  break;
            case 1:  d = g_fb + vx * W + (W - 1 - vy);             dx = W;  break;
            case 2:  d = g_fb + (H - 1 - vy) * W + (W - 1 - vx);   dx = -1; break;
            default: d = g_fb + (H - 1 - vx) * W + vy;             dx = -W; break;
        }
        for (int x = 0; x < w; x++, d += dx) *d = s[x];
    }
}
static void canvas_present(void){ blit_region(0, 0, VW, VH); }
static void fb_clear(void){ memset(g_fb, 0, SCREEN_WIDTH * SCREEN_HEIGHT * 2); }

// dotyk dava souradnice framebufferu -> virtualni souradnice (jako ZX emulator)
static void fb_to_virt(int fx, int fy, int *vx, int *vy){
    const int W = SCREEN_WIDTH, H = SCREEN_HEIGHT;
    switch (g_cfg.rot){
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
#define COL_HELP rgb565(170,200,255)
#define COL_BLK  rgb565(0,0,0)
#define COL_KEY  rgb565(40,40,70)
#define COL_HOLD rgb565(200,60,60)
#define COL_TIT  rgb565(0,0,120)
#define COL_BAR  rgb565(60,60,0)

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
static void dim_rect(int x, int y, int w, int h){
    int vw = VW, vh = VH;
    for (int yy = y; yy < y + h; yy++) for (int xx = x; xx < x + w; xx++)
        if (xx >= 0 && xx < vw && yy >= 0 && yy < vh){
            color_t c = g_canvas[yy * vw + xx];
            g_canvas[yy * vw + xx] = (c >> 2) & 0x39E7;
        }
}

// ================= obraz PC: g_vga (640x480) -> g_fit (320x240) -> platno =================
static color_t g_vga[VGA_W * VGA_H];       // kresli vga.c
static color_t g_fit[SCREEN_WIDTH * SCREEN_HEIGHT];
static int g_dirty_y0 = VGA_H, g_dirty_y1 = 0;  // radky zmenene od posledniho prekresleni
static volatile int g_emu_dirty = 0;
static uint64_t g_perf_frames = 0;
static void redraw(void *opaque, int x, int y, int w, int h){
    (void)opaque; (void)x; (void)w;
    if (y < g_dirty_y0) g_dirty_y0 = y;
    if (y + h > g_dirty_y1) g_dirty_y1 = y + h;
    g_emu_dirty = 1; g_perf_frames++;
}
// prumer 4 pixelu RGB565 (po slozkach, bez preteceni)
static inline uint32_t avg2(uint32_t a, uint32_t b){ return ((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1); }
static inline color_t avg4(color_t a, color_t b, color_t c, color_t d){ return (color_t)avg2(avg2(a, b), avg2(c, d)); }
static void fit_update(void){
    int y0 = g_dirty_y0 / 2, y1 = (g_dirty_y1 + 1) / 2;
    if (y1 > SCREEN_HEIGHT) y1 = SCREEN_HEIGHT;
    for (int y = y0; y < y1; y++){
        const color_t *s0 = g_vga + (2 * y) * VGA_W, *s1 = s0 + VGA_W;
        color_t *d = g_fit + y * SCREEN_WIDTH;
        for (int x = 0; x < SCREEN_WIDTH; x++, s0 += 2, s1 += 2) d[x] = avg4(s0[0], s0[1], s1[0], s1[1]);
    }
    g_dirty_y0 = VGA_H; g_dirty_y1 = 0;
}

// ---- textovy rezim VGA: vlastni vykresleni fontem 4x8 (jako XT emulator, ostre misto zmenseni) ----
static PC *g_pc = NULL;
static uint8_t g_font4[256][8];
static void font4_init(void){
    memcpy(g_font4, font4x8, sizeof(g_font4));
    // XT font konci u 0xBB: ramecky, stinovani a bloky (0xB0..0xDF) dogenerovat
    static const uint8_t arms[0xDA - 0xB3 + 1] = {
        3, 7, 7, 7, 6, 6, 7, 3, 6, 5, 5, 5, 6, 9, 13, 14, 11, 12, 15, 11,
        11, 9, 10, 13, 14, 11, 12, 15, 13, 13, 14, 14, 9, 9, 10, 10, 15, 15, 5, 10 };
    for (int c = 0xB3; c <= 0xDA; c++){
        uint8_t a = arms[c - 0xB3], *g = g_font4[c];
        memset(g, 0, 8);
        for (int r = 0; r < 8; r++){
            if ((a & 1) && r <= 3) g[r] |= 0x40;          // nahoru: sloupec 1
            if ((a & 2) && r >= 3) g[r] |= 0x40;          // dolu
        }
        if (a & 4) g[3] |= 0xC0;                           // vlevo: radek 3
        if (a & 8) g[3] |= 0x70;                           // vpravo
    }
    for (int r = 0; r < 8; r++){
        g_font4[0xB0][r] = (r & 1) ? 0x00 : 0x50;
        g_font4[0xB1][r] = (r & 1) ? 0xA0 : 0x50;
        g_font4[0xB2][r] = (r & 1) ? 0xF0 : 0x50;
        g_font4[0xDB][r] = 0xF0;
        g_font4[0xDC][r] = r >= 4 ? 0xF0 : 0;
        g_font4[0xDF][r] = r < 4 ? 0xF0 : 0;
        g_font4[0xDD][r] = 0xC0;
        g_font4[0xDE][r] = 0x30;
    }
}
static struct { int ok, w, h, lo, start, cur, cur_on, ch; const uint8_t *ram; const uint32_t *pal; } g_txt;
static void text_state(void){
    g_txt.ok = 0;
    if (!g_pc) return;
    g_txt.ok = vga_text_state(g_pc->vga, &g_txt.ram, &g_txt.w, &g_txt.h, &g_txt.lo, &g_txt.start,
                              &g_txt.cur, &g_txt.cur_on, &g_txt.pal, &g_txt.ch);
}
// text pujde vlastnim fontem? 80/40 sloupcu a max 30 radku (43/50 radku = zmenseny obraz)
static int text_native(void){
    return g_txt.ok && (g_txt.w == 80 || g_txt.w == 40) && g_txt.h >= 1 && g_txt.h <= 30;
}
// kresli textovou obrazovku do platna (pw x ph): na sirku 4x9 (40 sl.: 8x9), na vysku 3x7
static void render_text(int pw, int ph){
    int vw = VW;
    int portrait = PORTRAIT;
    int cw = portrait ? 3 : 4, rh = portrait ? 7 : 9, r0 = portrait ? 1 : 0;
    int xs = (g_txt.w == 40) ? 2 : 1;                  // 40 sloupcu: zdvojit sirku
    int tw = g_txt.w * cw * xs, th = g_txt.h * rh;
    int ox = (pw - tw) / 2, oy = (ph - th) / 2;
    if (ox < 0) ox = 0;
    if (oy < 0) oy = 0;
    for (int y = 0; y < ph; y++) memset(g_canvas + y * vw, 0, pw * 2);
    for (int row = 0; row < g_txt.h; row++)
        for (int col = 0; col < g_txt.w; col++){
            int i = row * g_txt.lo / 4 + col;
            uint16_t ca = *(const uint16_t *)(g_txt.ram + (((g_txt.start + i) * 4) & 0x1fffe));
            uint8_t ch = ca & 0xff, at = ca >> 8;
            color_t fg = g_txt.pal[at & 15], bg = g_txt.pal[at >> 4];
            int cur = g_txt.cur_on && i == g_txt.cur;
            const uint8_t *g = g_font4[ch];
            for (int r = 0; r < rh; r++){
                int y = oy + row * rh + r;
                if (y >= ph) break;
                uint8_t bits = (r + r0 < 8) ? g[r + r0] : 0;
                if (portrait) bits <<= 1;                  // na vysku jen sloupce 1..3
                if (cur && r >= rh - 2) bits = 0xF0;        // kurzor = podtrzitko
                color_t *d = g_canvas + y * vw + ox + col * cw * xs;
                for (int b = 0; b < cw; b++){
                    color_t c = (bits & (0x80 >> b)) ? fg : bg;
                    for (int k = 0; k < xs; k++) *d++ = c;
                }
            }
        }
}
static uint64_t g_mouse_t = 0;          // posledni pohyb mysi (ZOOM v textu jinak sleduje kurzor)

// oblast obrazu PC ve virtualnich souradnicich; na vysku je pod obrazem panel (touchpad/OSK)
#define PANEL_Y 180
static void pic_rect(int *w, int *h){
    if (PORTRAIT){ *w = 240; *h = PANEL_Y; } else { *w = 320; *h = 240; }
}

// odhad polohy kurzoru mysi v hostu (v pixelech g_vga). PS/2 je relativni; na okrajich se
// odhad i kurzor ve Windows zastavi stejne, takze se chyba sama srovna.
static int g_mx = VGA_W / 2, g_my = VGA_H / 2;
static void view_origin(int *ox, int *oy){
    int w, h; pic_rect(&w, &h);
    int cx = g_mx, cy = g_my;
    if (g_txt.ok && g_txt.w > 0 && now_ms() - g_mouse_t > 3000){   // text: vyrez za kurzorem
        int lines = g_txt.h * g_txt.ch;
        int col = g_txt.cur % g_txt.w, row = g_txt.cur / g_txt.w;
        cx = (VGA_W - g_txt.w * 8) / 2 + col * 8;
        cy = (VGA_H - lines) / 2 + row * g_txt.ch;
    }
    int x = cx - w / 2, y = cy - h / 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > VGA_W - w) x = VGA_W - w;
    if (y > VGA_H - h) y = VGA_H - h;
    *ox = x; *oy = y;
}
static void render_pic(void){
    int w, h; pic_rect(&w, &h);
    int vw = VW;
    text_state();
    if (g_cfg.view == VIEW_ZOOM){
        int ox, oy; view_origin(&ox, &oy);
        for (int y = 0; y < h; y++) memcpy(g_canvas + y * vw, g_vga + (oy + y) * VGA_W + ox, w * 2);
    } else if (text_native()){
        render_text(w, h);
    } else if (!PORTRAIT){
        memcpy(g_canvas, g_fit, sizeof(g_fit));
    } else {
        // 320x240 -> 240x180 (kazdy 4. sloupec a radek vynechan)
        for (int y = 0; y < h; y++){
            const color_t *s = g_fit + (y * 4 / 3) * SCREEN_WIDTH;
            color_t *d = g_canvas + y * vw;
            for (int x = 0; x < w; x++) d[x] = s[x * 4 / 3];
        }
    }
}
// virtualni souradnice v obraze -> pixel g_vga
static void virt_to_vga(int vx, int vy, int *gx, int *gy){
    if (g_cfg.view == VIEW_ZOOM){ int ox, oy; view_origin(&ox, &oy); *gx = ox + vx; *gy = oy + vy; }
    else if (PORTRAIT){ *gx = vx * 8 / 3; *gy = vy * 8 / 3; }
    else { *gx = vx * 2; *gy = vy * 2; }
}
// meritko pohybu prstu (virtualni px) -> pixely g_vga, x256
static int touch_scale(void){ return g_cfg.view == VIEW_ZOOM ? 256 : PORTRAIT ? 683 : 512; }

// ================= vstup: pinpad, dotyk, OTG =================
static int g_kfd = -1, g_tfd = -1;
#define MAX_OTG 8
static int g_ofd[MAX_OTG], g_onum[MAX_OTG], g_notg = 0;
static char g_otg_info[48] = "none";
static char g_skip_dev[4][32];

static void dev_resolve(const char *link, char *out){
    char t[64]; int n = readlink(link, t, sizeof(t) - 1);
    if (n <= 0){ out[0] = 0; return; }
    t[n] = 0;
    if (t[0] == '/') snprintf(out, 32, "%s", t); else snprintf(out, 32, "/dev/%s", t);
}
static void input_open(void){
    g_kfd = open(KEYPAD_PATH, O_RDWR | O_NONBLOCK);
    g_tfd = open(TOUCH_PATH, O_RDONLY | O_NONBLOCK);
    dev_resolve("/dev/keypad", g_skip_dev[0]);
    dev_resolve("/dev/keypad_ped", g_skip_dev[1]);
    dev_resolve("/dev/tp", g_skip_dev[2]);
    dev_resolve("/dev/tp_ped", g_skip_dev[3]);
    printf("[INPUT] keypad=%d tp=%d\n", g_kfd, g_tfd); FL();
}
// OTG (USB klavesnice/mys): /dev/input/event0..15 krome keypadu a dotyku, hotplug kazde 2 s.
// Prava k nodum dava AI/root-ssh/fixinput.so.
static void otg_scan(void){
    static uint64_t last = 0;
    uint64_t t = now_ms();
    if (last && t - last < 2000) return;
    last = t;
    int noperm = -1;
    for (int n = 0; n < 16 && g_notg < MAX_OTG; n++){
        char p[32]; snprintf(p, sizeof(p), "/dev/input/event%d", n);
        int skip = 0;
        for (int i = 0; i < 4; i++) if (!strcmp(p, g_skip_dev[i])) skip = 1;
        for (int i = 0; i < g_notg; i++) if (g_onum[i] == n) skip = 1;
        if (n < 4 && !g_skip_dev[0][0]) skip = 1;
        if (skip) continue;
        int fd = open(p, O_RDONLY | O_NONBLOCK);
        if (fd < 0){ if (errno == EACCES){ noperm = n; static int w[16]; if (!w[n]){ w[n] = 1; printf("[OTG] %s: bez prav (patch 5)\n", p); FL(); } } continue; }
        char name[64] = "?";
        ioctl(fd, EVIOCGNAME(sizeof(name)), name);
        printf("[OTG] pripojeno %s \"%s\"\n", p, name); FL();
        g_ofd[g_notg] = fd; g_onum[g_notg] = n; g_notg++;
    }
    if (g_notg) snprintf(g_otg_info, sizeof(g_otg_info), "%d device(s) OK", g_notg);
    else if (noperm >= 0) snprintf(g_otg_info, sizeof(g_otg_info), "event%d no access (fixinput)", noperm);
    else snprintf(g_otg_info, sizeof(g_otg_info), "none");
}
static void otg_drop(int i){
    printf("[OTG] odpojeno event%d\n", g_onum[i]); FL();
    close(g_ofd[i]);
    g_ofd[i] = g_ofd[g_notg - 1]; g_onum[i] = g_onum[g_notg - 1]; g_notg--;
}

// Smer pinpadu podle otoceni: cislice stisknuta pri otoceni rot -> cislice v referencnim
// otoceni 2 (pro ktere jsou profily), aby "nahoru" zustalo nahoru.
static int pad_rotate(int code){
    static const uint8_t T[4][9] = {        // [rot][cislice 1..9] -> cislice pri rot 2
        { 9, 8, 7, 6, 5, 4, 3, 2, 1 },          // rot 0: obracene naleato
        { 3, 6, 9, 2, 5, 8, 1, 4, 7 },          // rot 1: na vysku (2 nahoru)
        { 1, 2, 3, 4, 5, 6, 7, 8, 9 },          // rot 2: referencni
        { 3, 6, 9, 2, 5, 8, 1, 4, 7 },          // rot 3: na vysku obracene (jako ZX)
    };
    if (code < SC_1 || code > SC_9) return code;
    return SC_1 - 1 + T[g_cfg.rot][code - SC_1];
}

// ---- navigace v menu (fronta udalosti) ----
enum { NAV_NONE, NAV_UP, NAV_DOWN, NAV_LEFT, NAV_RIGHT, NAV_OK, NAV_BACK, NAV_TAP, NAV_ZERO, NAV_LT };
static int g_navq[32], g_navn;
static int g_tap_x, g_tap_y;
static void nav_push(int n){ if (g_navn < 32) g_navq[g_navn++] = n; }
static int nav_next(void){
    if (!g_navn) return NAV_NONE;
    int n = g_navq[0];
    memmove(g_navq, g_navq + 1, --g_navn * sizeof(int));
    return n;
}
// pinpad -> navigace (6 nahoru pri rot 2, toci se s displejem)
static int pad_nav(int code){
    switch (pad_rotate(code)){
        case 7: return NAV_UP;      // 6
        case 5: return NAV_DOWN;    // 4
        case 3: return NAV_LEFT;    // 2
        case 9: return NAV_RIGHT;   // 8
    }
    if (code == SC_5 || code == SC_ENTER) return NAV_OK;
    if (code == SC_ESC) return NAV_BACK;
    if (code == SC_0) return NAV_ZERO;
    if (code == SC_BACK) return NAV_LT;
    return NAV_NONE;
}

// ================= PC klavesnice + mys =================
#define MIN_HOLD_MS   60     // kratke tuknuti se jinak ztrati (hra si nevsimne)
#define REPEAT_DELAY  500
#define REPEAT_RATE   80
static uint64_t g_pc_down_at[256];   // 0 = nedrzeno (index = scankod / akce mysi)
static uint64_t g_pc_up_at[256];     // odlozene uvolneni (0 = zadne)
static uint64_t g_pc_rep_at[256];    // dalsi typematic opakovani
static int g_ms_buttons = 0;         // bit0 = leve, bit1 = prave, bit2 = prostredni
static uint64_t g_ms_move_since = 0;

// ---- vmmouse: absolutni mys VMware (port 0x5658) pro ovladac VBADOS (VBMOUSE.EXE + VBMOUSE.DRV) ----
// Polohu kurzoru pocita pc386 (g_mx/g_my), do Windows jdou jen souradnice 0..65535 -> zadne
// zrychleni ani ztracene pakety. Bez ovladace (DOS hry) zustava klasicka PS/2 mys.
#define VMM_QSIZE 1024
static uint32_t g_vmq[VMM_QSIZE];
static int g_vmq_n, g_vm_abs, g_vm_status;
static void vmm_reset(void){ g_vmq_n = 0; g_vm_abs = 0; g_vm_status = 0; }
static void vmm_event(void){
    if (!g_pc) return;
    uint32_t b = ((g_ms_buttons & 1) ? 0x20 : 0) | ((g_ms_buttons & 2) ? 0x10 : 0) | ((g_ms_buttons & 4) ? 0x08 : 0);
    uint32_t x = (uint32_t)(g_mx * 65535 / (VGA_W - 1)), y = (uint32_t)(g_my * 65535 / (VGA_H - 1));
    // absolutni mys: zalezi jen na posledni poloze -> cekajici udalost se stejnymi tlacitky prepsat,
    // fronta tak nikdy nepreteka a cilova poloha se nikdy neztrati (Windows na PAXu odebiraji pomalu)
    if (g_vmq_n >= 4 && g_vmq[g_vmq_n - 4] == b){ g_vmq[g_vmq_n - 3] = x; g_vmq[g_vmq_n - 2] = y; }
    else if (g_vmq_n <= VMM_QSIZE - 4){ g_vmq[g_vmq_n++] = b; g_vmq[g_vmq_n++] = x; g_vmq[g_vmq_n++] = y; g_vmq[g_vmq_n++] = 0; }
    ps2_mouse_fake_event(g_pc->mouse);            // IRQ12 -> ovladac si data precte
}
// volat z hlavni smycky: dokud ve fronte neco ceka, znovu vyvolat preruseni (kdyby se ztratilo)
static uint64_t g_vmm_kick;
static void vmm_pump(void){
    if (!g_vm_abs || !g_vmq_n || !g_pc) return;
    uint64_t t = now_ms();
    if (t - g_vmm_kick < 30) return;
    g_vmm_kick = t;
    ps2_mouse_fake_event(g_pc->mouse);
}
static void vmport_cb(uint32_t *r){              // r: EAX ECX EDX EBX ESP EBP ESI EDI
    switch (r[1] & 0xffff){
        case 10:                                  // GETVERSION
            r[3] = 0x564D5868; r[0] = 6; break;
        case 41: {                                // VMMOUSE_COMMAND
            uint32_t c = r[3];
            if (c == 0x45414552){ g_vm_status = 0; if (g_vmq_n < VMM_QSIZE) g_vmq[g_vmq_n++] = 0x3442554a; }   // READ_ID
            else if (c == 0x000000f5){ g_vm_status = 0xffff; g_vm_abs = 0; g_vmq_n = 0; }                     // DISABLE
            else if (c == 0x4c455252){ g_vm_abs = 0; }                                                       // RELATIVE
            else if (c == 0x53424152){ if (!g_vm_abs){ printf("[MOUSE] vmmouse: absolutni rezim (VBMOUSE)\n"); FL(); } g_vm_abs = 1; }
            break;
        }
        case 40:                                  // VMMOUSE_STATUS
            r[0] = ((uint32_t)g_vm_status << 16) | (uint32_t)g_vmq_n; break;
        case 39: {                                // VMMOUSE_DATA
            int n = (int)r[3];
            if (n < 1 || n > 4 || n > g_vmq_n){ g_vm_status = 0xffff; break; }
            uint32_t d[4] = { 0, 0, 0, 0 };
            for (int i = 0; i < n; i++) d[i] = g_vmq[i];
            memmove(g_vmq, g_vmq + n, (g_vmq_n - n) * sizeof(uint32_t)); g_vmq_n -= n;
            r[0] = d[0]; r[3] = d[1]; r[1] = d[2]; r[2] = d[3];
            break;
        }
    }
}

static void mouse_move(int dx, int dy){
    if (!g_pc || (!dx && !dy)) return;
    g_mouse_t = now_ms();
    g_mx += dx; g_my += dy;
    if (g_mx < 0) g_mx = 0;
    if (g_my < 0) g_my = 0;
    if (g_mx > VGA_W - 1) g_mx = VGA_W - 1;
    if (g_my > VGA_H - 1) g_my = VGA_H - 1;
    if (g_vm_abs) vmm_event();                    // Windows s VBMOUSE: jen souradnice
    else ps2_mouse_event(g_pc->mouse, dx, dy, 0, g_ms_buttons);
}
static void mouse_buttons(int b){
    g_ms_buttons = b;
    if (!g_pc) return;
    if (g_vm_abs) vmm_event();
    else ps2_mouse_event(g_pc->mouse, 0, 0, 0, b);
}
// kurzor do leveho horniho rohu (srovnani odhadu s hostem)
static void mouse_sync(void){
    if (g_vm_abs){ g_mx = 0; g_my = 0; vmm_event(); return; }
    for (int i = 0; i < 8; i++) if (g_pc) ps2_mouse_event(g_pc->mouse, -127, -127, 0, g_ms_buttons);
    g_mx = 0; g_my = 0;
}
static void key_send(uint8_t sc, int down){
    if (!g_pc) return;
    if (is_mouse(sc)){
        int bit = sc == MS_LB ? 1 : sc == MS_RB ? 2 : 0;
        if (bit) mouse_buttons(down ? (g_ms_buttons | bit) : (g_ms_buttons & ~bit));
        return;                       // pohyb resi mouse_tick()
    }
    ps2_put_keycode(g_pc->kbd, down, sc);
}
static void pc_down(uint8_t sc){
    if (!sc || !g_pc) return;
    uint64_t t = now_ms();
    g_pc_up_at[sc] = 0;
    if (g_pc_down_at[sc]) return;
    g_pc_down_at[sc] = t;
    g_pc_rep_at[sc] = t + REPEAT_DELAY;
    key_send(sc, 1);
}
static void pc_up(uint8_t sc){
    if (!sc || !g_pc || !g_pc_down_at[sc]) return;
    uint64_t t = now_ms();
    if (t - g_pc_down_at[sc] < MIN_HOLD_MS){ g_pc_up_at[sc] = g_pc_down_at[sc] + MIN_HOLD_MS; return; }
    g_pc_down_at[sc] = 0; g_pc_up_at[sc] = 0;
    key_send(sc, 0);
}
// pohyb mysi z pinpadu/OSK podle drzenych smeru; rychlost roste s dobou drzeni (1 -> 8 px / 20 ms)
static void mouse_tick(void){
    static uint64_t last = 0;
    uint64_t t = now_ms();
    if (t - last < 20) return;
    last = t;
    int dx = 0, dy = 0;
    for (int sc = MS_UP; sc <= MS_DR; sc++){
        if (!g_pc_down_at[sc]) continue;
        if (sc == MS_UP || sc == MS_UL || sc == MS_UR)   dy--;
        if (sc == MS_DOWN || sc == MS_DL || sc == MS_DR) dy++;
        if (sc == MS_LEFT || sc == MS_UL || sc == MS_DL) dx--;
        if (sc == MS_RIGHT || sc == MS_UR || sc == MS_DR) dx++;
    }
    if (!dx && !dy){ g_ms_move_since = 0; return; }
    if (!g_ms_move_since) g_ms_move_since = t;
    int sp = 1 + (int)((t - g_ms_move_since) / 150);
    if (sp > 8) sp = 8;
    mouse_move(dx * sp, dy * sp);
}
static void pc_keys_tick(void){
    uint64_t t = now_ms();
    for (int sc = 1; sc < 256; sc++){
        if (!g_pc_down_at[sc]) continue;
        if (g_pc_up_at[sc] && t >= g_pc_up_at[sc]){
            g_pc_down_at[sc] = 0; g_pc_up_at[sc] = 0;
            key_send(sc, 0);
        } else if (!g_pc_up_at[sc] && !is_modifier(sc) && !is_mouse(sc) && t >= g_pc_rep_at[sc]){
            g_pc_rep_at[sc] = t + REPEAT_RATE;
            key_send(sc, 1);                   // typematic: opakovany make
        }
    }
    mouse_tick();
}

// OTG klavesy: Linux keycode jde primo do ps2_put_keycode (umi i E0 rozsirene)
static uint8_t g_otg_down[128];
static void otg_release_all(void){
    for (int k = 0; k < 128; k++)
        if (g_otg_down[k]){ g_otg_down[k] = 0; if (g_pc) ps2_put_keycode(g_pc->kbd, 0, k); }
}
static void pc_release_all(void){
    for (int sc = 1; sc < 256; sc++)
        if (g_pc_down_at[sc]){ g_pc_down_at[sc] = 0; g_pc_up_at[sc] = 0; key_send(sc, 0); }
    otg_release_all();
    mouse_buttons(0);
}

// ================= klavesnice na obrazovce (OSK) =================
static int g_osk_on = 0, g_osk_r = 2, g_osk_c = 0, g_osk_top = 0;
static uint8_t g_osk_sticky[4];      // drzene modifikatory (scankody), 0 = volno
static uint8_t g_osk_held = 0;       // klavesa drzena pres 5/Zel nebo dotykem

static int sticky_on(uint8_t sc){ for (int i = 0; i < 4; i++) if (g_osk_sticky[i] == sc) return 1; return 0; }
static void sticky_toggle(uint8_t sc){
    for (int i = 0; i < 4; i++) if (g_osk_sticky[i] == sc){ g_osk_sticky[i] = 0; pc_up(sc); return; }
    for (int i = 0; i < 4; i++) if (!g_osk_sticky[i]){ g_osk_sticky[i] = sc; pc_down(sc); return; }
}
static void sticky_release(void){
    for (int i = 0; i < 4; i++) if (g_osk_sticky[i]){ pc_up(g_osk_sticky[i]); g_osk_sticky[i] = 0; }
}
// geometrie OSK ve virtualnich souradnicich
static void osk_rect(int *x, int *y, int *w, int *h){
    if (PORTRAIT){ *x = 0; *y = PANEL_Y; *w = 240; *h = VH - PANEL_Y; return; }
    *w = 312; *h = 112; *x = 4;
    *y = g_osk_top ? 2 : SCREEN_HEIGHT - *h - 2;
}
static int osk_hit(int vx, int vy, int *r, int *c){
    int x, y, w, h; osk_rect(&x, &y, &w, &h);
    if (vx < x || vx >= x + w || vy < y || vy >= y + h) return 0;
    *c = (vx - x) * OSK_COLS / w; *r = (vy - y) * OSK_ROWS / h;
    return OSK[*r][*c].sc != 0;
}
// vykresli OSK; sel_r/sel_c = kurzor pinpadu (-1 = bez kurzoru)
static void osk_draw(int sel_r, int sel_c, int picking){
    int x0, y0, w, h; osk_rect(&x0, &y0, &w, &h);
    if (PORTRAIT) fill_rect(x0, y0, w, h, rgb565(10,10,10));
    else dim_rect(0, y0 - 2, SCREEN_WIDTH, h + 4);
    for (int r = 0; r < OSK_ROWS; r++)
        for (int c = 0; c < OSK_COLS; c++){
            const PcKey *k = &OSK[r][c];
            if (!k->sc) continue;
            int x = x0 + c * w / OSK_COLS, y = y0 + r * h / OSK_ROWS;
            int kw = x0 + (c + 1) * w / OSK_COLS - x, kh = y0 + (r + 1) * h / OSK_ROWS - y;
            int sel = (r == sel_r && c == sel_c);
            int held = !picking && (sticky_on(k->sc) || (g_osk_held && g_osk_held == k->sc));
            fill_rect(x + 1, y + 1, kw - 2, kh - 2, held ? COL_HOLD : sel ? COL_SEL : COL_KEY);
            int len = strlen(k->label), maxc = (kw - 2) / 6;
            if (len * 8 <= kw - 2) draw_text(x + (kw - len * 8) / 2, y + (kh - 8) / 2, k->label, sel ? COL_BLK : COL_TXT, len);
            else {                                    // uzka klavesa (na vysku): jen prvni znaky
                char t[4] = { k->label[0], len > 1 && maxc > 1 ? k->label[1] : 0, 0, 0 };
                int tl = strlen(t);
                draw_text(x + (kw - tl * 8) / 2, y + (kh - 8) / 2, t, sel ? COL_BLK : COL_TXT, tl);
            }
        }
}
static void osk_move(int *r, int *c, int nav){
    for (int i = 0; i < OSK_COLS; i++){
        if (nav == NAV_UP)    *r = (*r + OSK_ROWS - 1) % OSK_ROWS;
        if (nav == NAV_DOWN)  *r = (*r + 1) % OSK_ROWS;
        if (nav == NAV_LEFT)  *c = (*c + OSK_COLS - 1) % OSK_COLS;
        if (nav == NAV_RIGHT) *c = (*c + 1) % OSK_COLS;
        if (OSK[*r][*c].sc) return;
        if (nav == NAV_UP || nav == NAV_DOWN) nav = NAV_LEFT;
    }
}
// stisk/pusteni klavesy OSK (pinpad 5/Zel nebo dotyk)
static void osk_press(uint8_t sc, int down){
    if (down){
        if (is_modifier(sc)) sticky_toggle(sc);
        else { g_osk_held = sc; pc_down(sc); }
    } else if (g_osk_held){
        pc_up(g_osk_held); g_osk_held = 0;
        sticky_release();                          // Shift/Ctrl/Alt plati pro jednu klavesu
    }
}
// pinpad v rezimu OSK; vraci 1 kdyz se ma OSK zavrit
static int osk_key(int code, int val){
    if (code == SC_FUNC || code == SC_ESC){
        if (val == 1){ if (g_osk_held){ pc_up(g_osk_held); g_osk_held = 0; } return 1; }
        return 0;
    }
    if (code == SC_ALPHA){ if (val == 1) g_osk_top = !g_osk_top; return 0; }
    int nav = pad_nav(code);
    if (nav == NAV_OK){ osk_press(OSK[g_osk_r][g_osk_c].sc, val == 1); return 0; }
    if (val == 1 && nav >= NAV_UP && nav <= NAV_RIGHT) osk_move(&g_osk_r, &g_osk_c, nav);
    if (val == 1 && code == SC_0){ pc_down(0x39); pc_up(0x39); }    // 0 = mezernik
    if (val == 1 && code == SC_BACK){ pc_down(0x0E); pc_up(0x0E); } // < = backspace
    return 0;
}

// ================= dotyk =================
// Na vysku je pod obrazem panel: touchpad + tlacitka [LEVE][PRAVE][KLAV] (nebo OSK, kdyz je zapnuta).
#define BTN_Y (VH - 28)
static int g_tx, g_ty, g_tdown, g_tdown_prev;
static struct {
    int active;              // prst je dole (v oblasti mysi)
    int region;              // 0 mys, 1 OSK, 2 tlacitko
    int lx, ly, sx, sy;      // posledni / pocatecni virtualni pozice
    uint64_t t0, last_tap;
    int moved, drag, rclick;
    int osk_sc, btn;
} g_t;
static int g_req_menu = 0, g_req_osk = 0;
static int g_menu_mode = 1;

static void touch_mouse_down(int vx, int vy){
    uint64_t t = now_ms();
    g_t.region = 0; g_t.active = 1;
    g_t.lx = g_t.sx = vx; g_t.ly = g_t.sy = vy;
    g_t.t0 = t; g_t.moved = 0; g_t.rclick = 0;
    g_t.drag = (t - g_t.last_tap < 300);              // tuk + hned tah = tazeni s levym
    if (g_cfg.touch == TOUCH_ABS || (g_vm_abs && !PORTRAIT)){   // s VBMOUSE: kam tuknes, tam je kurzor
        int gx, gy; virt_to_vga(vx, vy, &gx, &gy);
        mouse_move(gx - g_mx, gy - g_my);
    }
    if (g_t.drag) mouse_buttons(g_ms_buttons | 1);
}
static void touch_mouse_move(int vx, int vy){
    int dx = vx - g_t.lx, dy = vy - g_t.ly;
    if (abs(vx - g_t.sx) > 6 || abs(vy - g_t.sy) > 6) g_t.moved = 1;
    if (!dx && !dy) return;
    g_t.lx = vx; g_t.ly = vy;
    if (g_cfg.touch == TOUCH_ABS || (g_vm_abs && !PORTRAIT)){
        int gx, gy; virt_to_vga(vx, vy, &gx, &gy);
        if (g_t.moved && !(g_ms_buttons & 1)) mouse_buttons(g_ms_buttons | 1);   // tah = drzene leve
        mouse_move(gx - g_mx, gy - g_my);
    } else {
        int s = touch_scale();
        mouse_move(dx * s / 256, dy * s / 256);
    }
}
static void touch_mouse_up(void){
    uint64_t t = now_ms();
    if (g_ms_buttons & 1) mouse_buttons(g_ms_buttons & ~1);
    else if (!g_t.moved && !g_t.rclick && t - g_t.t0 < 300){
        pc_down(MS_LB); pc_up(MS_LB);                 // klik (drzi MIN_HOLD_MS)
        g_t.last_tap = t;
    }
    g_t.active = 0;
}
// dlouhy stisk bez pohybu = prave tlacitko
static void touch_tick(void){
    if (g_t.active && g_t.region == 0 && !g_t.moved && !g_t.rclick && !(g_ms_buttons & 1) &&
        now_ms() - g_t.t0 > 700){
        g_t.rclick = 1;
        pc_down(MS_RB); pc_up(MS_RB);
    }
}
static void touch_sync(void){
    int vx, vy;
    fb_to_virt(g_tx, g_ty, &vx, &vy);
    int press = g_tdown && !g_tdown_prev, release = !g_tdown && g_tdown_prev;
    g_tdown_prev = g_tdown;
    if (press){ printf("[TP] raw %d,%d -> %d,%d\n", g_tx, g_ty, vx, vy); FL(); }
    if (g_menu_mode){
        if (press){ g_tap_x = vx; g_tap_y = vy; nav_push(NAV_TAP); }
        return;
    }
    if (press){
        int r, c, pw, ph; pic_rect(&pw, &ph);
        if (g_osk_on && osk_hit(vx, vy, &r, &c)){
            g_t.region = 1; g_t.active = 1; g_t.osk_sc = OSK[r][c].sc;
            osk_press(g_t.osk_sc, 1);
        } else if (PORTRAIT && !g_osk_on && vy >= BTN_Y){
            g_t.region = 2; g_t.active = 1; g_t.btn = vx * 3 / VW;
            if (g_t.btn == 0) mouse_buttons(g_ms_buttons | 1);
            else if (g_t.btn == 1) mouse_buttons(g_ms_buttons | 2);
            else g_req_osk = 1;
        } else if (PORTRAIT && g_osk_on && vy >= PANEL_Y){
            g_t.active = 0;                           // mezera v OSK
        } else touch_mouse_down(vx, vy);
    } else if (release && g_t.active){
        if (g_t.region == 1) osk_press(g_t.osk_sc, 0);
        else if (g_t.region == 2){
            if (g_t.btn == 0) mouse_buttons(g_ms_buttons & ~1);
            else if (g_t.btn == 1) mouse_buttons(g_ms_buttons & ~2);
        } else touch_mouse_up();
        g_t.active = 0;
    } else if (g_tdown && g_t.active && g_t.region == 0) touch_mouse_move(vx, vy);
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

// ---- pinpad ve hre: profil klaves (+ otoceni smeru), FUNC = OSK, X = pauza ----
static int8_t g_pk_active[NPK];
static uint8_t g_pk_sc[NPK];
static void pk_release_all(void){
    for (int i = 0; i < NPK; i++) if (g_pk_active[i]){ pc_up(g_pk_sc[i]); g_pk_active[i] = 0; }
}
static void pad_game(int code, int val){
    if (val == 2) return;
    if (g_osk_on){
        if (osk_key(code, val)){ g_osk_on = 0; sticky_release(); }
        return;
    }
    if (code == SC_ESC){ if (val == 1) g_req_menu = 1; return; }
    if (code == SC_FUNC){ if (val == 1){ pk_release_all(); g_osk_on = 1; } return; }
    int k = pk_index(prof_rotates(g_cfg.profile) ? pad_rotate(code) : code);
    if (k < 0) return;
    if (val == 1){
        g_pk_sc[k] = g_cfg.map[g_cfg.profile][k];
        g_pk_active[k] = 1;
        pc_down(g_pk_sc[k]);
    } else if (g_pk_active[k]){
        g_pk_active[k] = 0;
        pc_up(g_pk_sc[k]);
    }
}
// pohyb mysi (OTG i BT) se sbira sem a posila po malych krocich v bt_pump()
static int g_bt_mdx, g_bt_mdy;
// OTG: klavesnice + mys
static void otg_event(const struct input_event *ev){
    if (g_menu_mode){
        if (ev->type != EV_KEY || ev->value == 0) return;
        switch (ev->code){
            case KEY_UP: nav_push(NAV_UP); break;
            case KEY_DOWN: nav_push(NAV_DOWN); break;
            case KEY_LEFT: case KEY_PAGEUP: nav_push(NAV_LEFT); break;
            case KEY_RIGHT: case KEY_PAGEDOWN: nav_push(NAV_RIGHT); break;
            case KEY_ENTER: case KEY_KPENTER: case KEY_SPACE: nav_push(NAV_OK); break;
            case KEY_ESC: case KEY_F12: nav_push(NAV_BACK); break;
            case KEY_BACKSPACE: nav_push(NAV_LT); break;
            case BTN_LEFT: nav_push(NAV_OK); break;
            case BTN_RIGHT: nav_push(NAV_BACK); break;
        }
        return;
    }
    if (ev->type == EV_REL){
        static long nrel = 0;
        if ((nrel++ % 100) == 0){ printf("[OTG] mys REL #%ld code %d val %d (menu %d)\n", nrel, ev->code, ev->value, g_menu_mode); FL(); }
        if (ev->code == REL_X) g_bt_mdx += ev->value;          // jako BT: slouceni X+Y, male kroky
        else if (ev->code == REL_Y) g_bt_mdy += ev->value;
        else if (ev->code == REL_WHEEL && g_pc) ps2_mouse_event(g_pc->mouse, 0, 0, -ev->value, g_ms_buttons);
        return;
    }
    if (ev->type != EV_KEY) return;
    int c = ev->code, v = ev->value;
    if (c == BTN_LEFT || c == BTN_RIGHT || c == BTN_MIDDLE){
        int bit = c == BTN_LEFT ? 1 : c == BTN_RIGHT ? 2 : 4;
        mouse_buttons(v ? (g_ms_buttons | bit) : (g_ms_buttons & ~bit));
        return;
    }
    if (c == KEY_F12 || c == KEY_PAUSE){ if (v == 1) g_req_menu = 1; return; }
    if (c <= 0 || c >= 128 || !g_pc) return;
    if (v == 0){ if (g_otg_down[c]){ g_otg_down[c] = 0; ps2_put_keycode(g_pc->kbd, 0, c); } }
    else { g_otg_down[c] = 1; ps2_put_keycode(g_pc->kbd, 1, c); }   // 2 = autorepeat z klavesnice
}

// ================= Bluetooth (BTstack pax_hid_host, patch.so menu 6) =================
// Klavesnice / mys / gamepad z /tmp/btinput.state (btinput.h) -> stejne udalosti jako OTG.
#include "btinput.h"
static const uint8_t g_hid2linux[0x68] = {          // HID usage (page 7) -> Linux keycode
      0,  0,  0,  0, 30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38,
     50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44,  2,  3,
      4,  5,  6,  7,  8,  9, 10, 11, 28,  1, 14, 15, 57, 12, 13, 26,
     27, 43, 43, 39, 40, 41, 51, 52, 53, 58, 59, 60, 61, 62, 63, 64,
     65, 66, 67, 68, 87, 88, 99, 70,119,110,102,104,111,107,109,106,
    105,108,103, 69, 98, 55, 74, 78, 96, 79, 80, 81, 75, 76, 77, 71,
     72, 73, 82, 83, 86,127,116,117 };
static const uint8_t g_hidmod2linux[8] = { 29, 42, 56, 125, 97, 54, 100, 126 };   // E0..E7
static btin_reader_t g_bt;
static char g_bt_info[32] = "not running";
static void bt_ev(int type, int code, int val){
    struct input_event ev; memset(&ev, 0, sizeof ev);
    ev.type = type; ev.code = code; ev.value = val;
    otg_event(&ev);
}
static void bt_on_key(int usage, int pressed, void *u){
    (void)u;
    int kc = usage < 0x68 ? g_hid2linux[usage] : (usage >= 0xE0 && usage <= 0xE7) ? g_hidmod2linux[usage - 0xE0] : 0;
    if (kc) bt_ev(EV_KEY, kc, pressed);
}
// pohyb se sbira a posila jednim PS/2 paketem (X+Y spolu), velke skoky po castech (g_bt_mdx/y vyse)
static void bt_on_mouse(int dx, int dy, int w, unsigned b, void *u){
    (void)u;
    static unsigned last_b = 0;
    g_bt_mdx += dx; g_bt_mdy += dy;
    if (w) bt_ev(EV_REL, REL_WHEEL, w);
    unsigned ch = b ^ last_b;
    if (ch & 1) bt_ev(EV_KEY, BTN_LEFT, b & 1);
    if (ch & 2) bt_ev(EV_KEY, BTN_RIGHT, (b >> 1) & 1);
    if (ch & 4) bt_ev(EV_KEY, BTN_MIDDLE, (b >> 2) & 1);
    last_b = b;
}
// gamepad -> klavesy: smery = sipky, tlacitka 1..4 = Ctrl, Alt, mezernik, Enter,
// 5/6 (L/R) = Shift / Z, select = Esc, start = Enter
static void bt_joy(void){
    static uint16_t last = 0;
    static const uint16_t keys[12] = { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_LEFTCTRL, KEY_LEFTALT,
                                       KEY_SPACE, KEY_ENTER, KEY_LEFTSHIFT, KEY_Z, KEY_ESC, KEY_ENTER };
    const btin_state_t *s = g_bt.s;
    if (!s) return;
    uint16_t m = 0;
    if (s->connected & BTIN_CONN_JOYSTICK){
        int h = s->joy_hat, x = s->joy_axis[0], y = s->joy_axis[1];
        if (h == 7 || h == 0 || h == 1 || y < -16000) m |= 1;
        if (h == 3 || h == 4 || h == 5 || y >  16000) m |= 2;
        if (h == 5 || h == 6 || h == 7 || x < -16000) m |= 4;
        if (h == 1 || h == 2 || h == 3 || x >  16000) m |= 8;
        uint32_t b = s->joy_buttons;
        for (int i = 0; i < 6; i++) if (b & (1u << i)) m |= 16 << i;
        if (b & ((1u << 6) | (1u << 8) | (1u << 10))) m |= 1 << 10;    // select (podle modelu 7/9/11)
        if (b & ((1u << 7) | (1u << 9) | (1u << 11))) m |= 1 << 11;    // start
    }
    uint16_t ch = m ^ last;
    for (int i = 0; i < 12; i++) if (ch & (1 << i)) bt_ev(EV_KEY, keys[i], (m >> i) & 1);
    last = m;
}
static void bt_mouse_flush(void){
    // cely nasbirany pohyb (nic se nezahazuje), rozdeleny na kroky max 24 bodu;
    // emulace PS/2 si zbytek sama posle dalsimi pakety, jak je Windows odebiraji
    if (g_menu_mode){ g_bt_mdx = g_bt_mdy = 0; return; }
    while (g_bt_mdx || g_bt_mdy){
        int sx = g_bt_mdx > 120 ? 120 : g_bt_mdx < -120 ? -120 : g_bt_mdx;   // malo paketu = malo preruseni
        int sy = g_bt_mdy > 120 ? 120 : g_bt_mdy < -120 ? -120 : g_bt_mdy;
        mouse_move(sx, sy);
        g_bt_mdx -= sx; g_bt_mdy -= sy;
    }
}
static void bt_pump(void){
    static uint64_t next_try = 0;
    bt_mouse_flush();
    if (!g_bt.s){
        uint64_t t = now_ms();
        if (t < next_try) return;
        next_try = t + 2000;                       // BT se muze spustit az pozdeji
        if (!btin_open(&g_bt)){
            static int logged = 0;
            if (!logged){ logged = 1; printf("[BT] %s: %s\n", BTIN_PATH, access(BTIN_PATH, R_OK) ? strerror(errno) : "bad magic / mmap"); FL(); }
            return;
        }
        printf("[BT] pripojeno k %s\n", BTIN_PATH); FL();
    }
    btin_poll(&g_bt, bt_on_key, bt_on_mouse, 0);
    bt_joy();
    uint32_t c = g_bt.s->connected;
    snprintf(g_bt_info, sizeof g_bt_info, "%s%s%s%s", c ? "" : "no device",
             (c & BTIN_CONN_KEYBOARD) ? "kbd " : "", (c & BTIN_CONN_MOUSE) ? "mouse " : "", (c & BTIN_CONN_JOYSTICK) ? "pad" : "");
}

static void input_pump(void){
    bt_pump();
    struct input_event ev[16];
    int n;
    if (g_kfd >= 0)
        while ((n = read(g_kfd, ev, sizeof(ev))) >= (int)sizeof(ev[0]))
            for (int i = 0; i < n / (int)sizeof(ev[0]); i++){
                if (ev[i].type != EV_KEY || ev[i].value < 0 || ev[i].value > 2) continue;
                if (g_menu_mode){ if (ev[i].value == 1){ int nv = pad_nav(ev[i].code); if (nv) nav_push(nv); } }
                else pad_game(ev[i].code, ev[i].value);
            }
    if (g_tfd >= 0)
        while ((n = read(g_tfd, ev, sizeof(ev))) >= (int)sizeof(ev[0]))
            for (int i = 0; i < n / (int)sizeof(ev[0]); i++) touch_event(&ev[i]);
    for (int o = 0; o < g_notg; o++){
        while ((n = read(g_ofd[o], ev, sizeof(ev))) >= (int)sizeof(ev[0]))
            for (int i = 0; i < n / (int)sizeof(ev[0]); i++) otg_event(&ev[i]);
        if (n < 0 && errno != EAGAIN && errno != EINTR){ otg_drop(o); o--; }
    }
    otg_scan();
}
// zahodi cekajici udalosti (ceka, az vstupy 150 ms mlci, max 1 s)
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
    g_tdown = g_tdown_prev = 0; g_t.active = 0;
    g_navn = 0; g_req_menu = 0; g_req_osk = 0;
}

// ================= tiskarna PAXu =================
// Tiskarna PAXu je jen termalni radek 384 bodu bez vlastni logiky (protokol jako ZX emulator /
// wifiprinter: 0x04 0x00 + radky po 48 B, MSB vlevo). Logiku tiskarny proto emulujeme:
// bajty z LPT1 se sbiraji a po FF / 2 s ticha se vytisknou podle rezimu g_cfg.prn:
//   AUTO   = cisty text -> TEXT, s grafikou -> EPSON otocene
//   EPSON  = jehlickova Epson FX (ESC/P): stranka 8" (960 x 2376 bodu, 120 x 216 dpi) se vytiskne
//            otocene v pruzich (80 sloupcu citelne) nebo zmensene na sirku papiru (cela stranka)
//   TEXT   = jen text, 48 znaku na radek (font 8x16), zalamovani
#define PRN_W   48
#define PRN_COL 48
static uint8_t g_lpt[65536];
static int g_lpt_n = 0;
static uint64_t g_lpt_last = 0;
static int g_lpt_ff = 0;
static void lpt_putc(uint8_t c){
    if (g_lpt_n < (int)sizeof(g_lpt)) g_lpt[g_lpt_n++] = c;
    g_lpt_last = now_ms();
    if (c == 0x0c) g_lpt_ff = 1;
}
static int prn_write(const uint8_t *rows, int lines){
    size_t sz = 2 + (size_t)lines * PRN_W;
    uint8_t *buf = malloc(sz);
    if (!buf) return 0;
    buf[0] = 0x04; buf[1] = 0x00;
    memcpy(buf + 2, rows, (size_t)lines * PRN_W);
    int ok = 0;
    int fd = open(PRINTER_PATH, O_WRONLY | O_CREAT, 0666);
    if (fd >= 0){ ok = write(fd, buf, sz) == (int)sz; fsync(fd); close(fd); }
    else perror("[PRN] open");
    free(buf);
    printf("[PRN] %d radku -> %s\n", lines, ok ? "OK" : "CHYBA"); FL();
    return ok;
}

// CP437 ramecky: ramena nahoru/dolu/vlevo/vpravo (1/2/4/8) pro 0xB3..0xDA (dvojite = jednoduche)
static const uint8_t BOX_ARMS[0xDA - 0xB3 + 1] = {
    3, 7, 7, 7, 6, 6, 7, 3, 6, 5, 5, 5, 6, 9, 13, 14, 11, 12, 15, 11,
    11, 9, 10, 13, 14, 11, 12, 15, 13, 13, 14, 14, 9, 9, 10, 10, 15, 15, 5, 10 };
// ASCII nahrada pro textovy rezim
static char cp437_ascii(uint8_t c){
    if (c < 128) return c;
    if (c >= 0xB3 && c <= 0xDA){ uint8_t a = BOX_ARMS[c - 0xB3]; return a == 12 ? '-' : a == 3 ? '|' : '+'; }
    if (c >= 0xB0 && c <= 0xB2) return '#';
    if (c >= 0xDB && c <= 0xDF) return '#';
    return '?';
}

// ---- textovy rezim: ESC sekvence se zahodi, CR ignorovan, LF/FF novy radek, zalomeni po 48 ----
static void prn_text(const uint8_t *d, int n){
    char line[PRN_COL + 1];
    int nl = 0, col = 0, esc = 0;
    static char lines[600][PRN_COL + 1];
    for (int i = 0; i < n && nl < 600; i++){
        uint8_t c = d[i];
        if (esc){ esc = 0; continue; }
        if (c == 0x1b){ esc = 1; continue; }
        if (c == '\r') continue;
        int brk = (c == '\n' || c == 0x0c);
        if (c == '\t'){ do line[col++] = ' '; while (col % 8 && col < PRN_COL); }
        else if (c == 8){ if (col) col--; }
        else if (c >= 32 && !brk) line[col++] = cp437_ascii(c);
        if (brk || col >= PRN_COL){ line[col] = 0; strcpy(lines[nl++], line); col = 0; }
    }
    if (col && nl < 600){ line[col] = 0; strcpy(lines[nl++], line); }
    while (nl && !lines[nl - 1][0]) nl--;            // prazdne radky na konci (FF) netisknout
    if (!nl) return;
    int h = nl * 18 + 40;
    uint8_t *rows = calloc((size_t)h, PRN_W);
    if (!rows) return;
    for (int l = 0; l < nl; l++)
        for (int k = 0; lines[l][k]; k++){
            const uint8_t *g = font8x8_basic[(uint8_t)lines[l][k] - 32];
            for (int ry = 0; ry < 16; ry++){
                uint8_t bits = g[ry / 2], out = 0;
                for (int b = 0; b < 8; b++) if (bits & (1 << b)) out |= 0x80 >> b;   // font LSB vlevo
                rows[(l * 18 + ry) * PRN_W + k] = out;
            }
        }
    prn_write(rows, h);
    free(rows);
}

// ---- Epson FX / ESC-P (9 jehel) do bitmapy stranky ----
#define EP_W     960            // 8" pri 120 dpi
#define EP_HMAX  2376           // 11" pri 216 dpi (svisla jednotka 1/216")
static uint8_t *g_page;         // EP_W x EP_HMAX, 1 = bod
static int g_page_h, g_page_xmax;   // pouzita vyska / sirka
static int g_ep_dry;            // AUTO: zkusebni pruchod, nic netisknout
static struct {
    int x, y, ls, cw;           // pozice (1/120", 1/216"), radkovani (1/216"), sirka znaku (1/120")
    int bold, dstrike, ul, wide, wide1, cond, italic, lmargin, rmargin, gfx;
    int st, cmd, need, have, gdpi, gbytes, gleft, gcol, gbyte0;
    uint8_t par[4];
} ep;
static void ep_reset(void){
    memset(&ep, 0, sizeof(ep));
    ep.ls = 36; ep.cw = 12; ep.rmargin = EP_W;
}
static void ep_dot(int x, int y){
    if (x < 0 || x >= EP_W || y < 0 || y >= EP_HMAX) return;
    g_page[y * EP_W + x] = 1;
    if (y + 1 > g_page_h) g_page_h = y + 1;
    if (x > g_page_xmax) g_page_xmax = x;
}
static void ep_rect(int x, int y, int w, int h){ for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) ep_dot(x + i, y + j); }
static void page_out(int mode);
static void ep_newline(int dy){
    ep.x = ep.lmargin; ep.wide1 = 0;
    ep.y += dy;
    if (ep.y + 27 > EP_HMAX){ page_out(g_cfg.prn); ep.y = 0; }   // konec stranky
}
static int ep_cellw(void){
    int w = ep.cond ? 7 : ep.cw;
    return (ep.wide || ep.wide1) ? w * 2 : w;
}
static void ep_char(uint8_t c){
    int cw = ep_cellw();
    if (ep.x + cw > ep.rmargin) ep_newline(ep.ls);
    int x0 = ep.x, y0 = ep.y;
    int gw = cw * 2 / 3;                              // znak 8 bodu ze 12 (zbytek mezera)
    if (c >= 0xB3 && c <= 0xDA){                      // ramecky: cary pres celou bunku
        uint8_t a = BOX_ARMS[c - 0xB3];
        int cx = x0 + cw / 2, cy = y0 + 12;
        if (a & 1) ep_rect(cx, y0 - 6, 2, cy - y0 + 6 + 3);
        if (a & 2) ep_rect(cx, cy, 2, ep.ls - 12 + 3);
        if (a & 4) ep_rect(x0, cy, cx - x0 + 2, 3);
        if (a & 8) ep_rect(cx, cy, x0 + cw - cx, 3);
    } else if (c >= 0xB0 && c <= 0xB2){               // stinovani
        int step = 4 - (c - 0xB0);
        for (int y = 0; y < 27; y += 3) for (int x = 0; x < cw; x += 2)
            if (((x / 2) + (y / 3)) % step == 0) ep_rect(x0 + x, y0 + y, 2, 3);
    } else if (c >= 0xDB && c <= 0xDF){               // bloky
        int l = 0, r = cw, t = -6, b = 30;
        if (c == 0xDC) t = 12; if (c == 0xDF) b = 12; if (c == 0xDD) r = cw / 2; if (c == 0xDE) l = cw / 2;
        ep_rect(x0 + l, y0 + t, r - l, b - t);
    } else {
        if (c < 32 || c > 126) c = '?';
        const uint8_t *g = font8x8_basic[c - 32];
        for (int ry = 0; ry < 8; ry++){
            int sh = ep.italic ? (7 - ry) / 2 : 0;
            for (int rx = 0; rx < 8; rx++){
                if (!(g[ry] & (1 << rx))) continue;
                int xa = x0 + sh + rx * gw / 8, xb = x0 + sh + (rx + 1) * gw / 8;
                if (xb <= xa) xb = xa + 1;
                ep_rect(xa, y0 + ry * 3, xb - xa + (ep.bold ? 1 : 0), 3 + (ep.dstrike ? 1 : 0));
            }
        }
    }
    if (ep.ul) ep_rect(x0, y0 + 25, cw, 2);
    ep.x += cw;
}
static int esc_params(uint8_t c){
    switch (c){
        case '3': case 'A': case 'J': case 'j': case '-': case 'W': case 'l': case 'Q': case '!':
        case 'S': case 'N': case 'C': case 'R': case 't': case 'x': case 'k': case 'p': case 'U':
        case 's': case 'r': case 'a': case 'q': case 'I': case 'w': case 'm': case '/': case '%':
        case 'i': case 'c': case 'b':
            return 1;
        case '$': case '\\': case '?': case 'e': case 'f': case 'K': case 'L': case 'Y': case 'Z':
            return 2;
        case '*': case '^': case '(': case ':': return 3;
    }
    return 0;
}
static int esc_dpi(int m){ static const int D[8] = { 60, 120, 120, 240, 80, 72, 90, 144 }; return D[m & 7]; }
static void ep_exec(void){
    uint8_t *p = ep.par;
    int n2 = p[0] | (p[1] << 8);
    switch (ep.cmd){
        case '@': { int y = ep.y; ep_reset(); ep.y = y; break; }
        case 'E': ep.bold = 1; break;     case 'F': ep.bold = 0; break;
        case 'G': ep.dstrike = 1; break;  case 'H': ep.dstrike = 0; break;
        case '4': ep.italic = 1; break;   case '5': ep.italic = 0; break;
        case '0': ep.ls = 27; break;      case '1': ep.ls = 21; break;      case '2': ep.ls = 36; break;
        case '3': ep.ls = p[0]; break;    case 'A': ep.ls = p[0] * 3; break;
        case 'J': ep.y += p[0]; break;    case 'j': ep.y -= p[0]; if (ep.y < 0) ep.y = 0; break;
        case '-': ep.ul = p[0] & 1; break;
        case 'W': ep.wide = p[0] & 1; break;
        case 'M': ep.cw = 10; break;      case 'P': ep.cw = 12; break;      case 'g': ep.cw = 8; break;
        case 0x0f: ep.cond = 1; break;    case 0x0e: ep.wide1 = 1; break;
        case 'l': ep.lmargin = p[0] * ep.cw; if (ep.x < ep.lmargin) ep.x = ep.lmargin; break;
        case 'Q': ep.rmargin = p[0] * ep.cw; if (ep.rmargin <= ep.lmargin || ep.rmargin > EP_W) ep.rmargin = EP_W; break;
        case '!': ep.cw = (p[0] & 1) ? 10 : 12; ep.cond = (p[0] >> 2) & 1; ep.bold = (p[0] >> 3) & 1;
                  ep.dstrike = (p[0] >> 4) & 1; ep.wide = (p[0] >> 5) & 1; ep.italic = (p[0] >> 6) & 1;
                  ep.ul = (p[0] >> 7) & 1; break;
        case '$': ep.x = ep.lmargin + n2 * 2; break;
        case '\\': ep.x += (int16_t)n2; if (ep.x < 0) ep.x = 0; break;
        case 'C': if (p[0] == 0){ ep.need = 1; ep.have = 0; ep.st = 2; ep.cmd = 'c' + 256; return; } break;
        case 'D': case 'B': ep.st = 4; return;                     // seznam az do NUL
        case 'K': case 'L': case 'Y': case 'Z': case '*': case '^': {
            int dpi, cnt;
            if (ep.cmd == '*' || ep.cmd == '^'){ dpi = esc_dpi(p[0]); cnt = p[1] | (p[2] << 8); }
            else { dpi = ep.cmd == 'K' ? 60 : ep.cmd == 'Z' ? 240 : 120; cnt = n2; }
            ep.gdpi = dpi; ep.gcol = 0; ep.gfx = 1;
            ep.gbytes = ep.cmd == '^' ? 2 : 1;
            ep.gleft = cnt * ep.gbytes;
            ep.gbyte0 = 0;
            if (ep.gleft > 0){ ep.st = 3; return; }
            break;
        }
        case '(': ep.gleft = p[1] | (p[2] << 8); if (ep.gleft > 0){ ep.st = 5; return; } break;
    }
    ep.st = 0;
}
static void ep_feed(uint8_t c){
    switch (ep.st){
        case 1:                                       // po ESC: prikaz
            ep.cmd = c; ep.need = esc_params(c); ep.have = 0;
            if (c == 0x0f || c == 0x0e){ ep_exec(); return; }
            if (!ep.need){ ep_exec(); return; }
            ep.st = 2; return;
        case 2:                                       // parametry
            if (ep.cmd == 'c' + 256){ ep.st = 0; return; }     // ESC C 0 n (delka v palcich)
            ep.par[ep.have++] = c;
            if (ep.have >= ep.need) ep_exec();
            return;
        case 3: {                                     // data grafiky
            if (ep.gbytes == 2){                      // ESC ^: 9 jehel = 2 bajty na sloupec
                if (!(ep.gleft & 1)){ ep.gbyte0 = c; ep.gleft--; return; }
                c = ep.gbyte0;
            }
            int x = ep.x + ep.gcol * 120 / ep.gdpi;
            int w = 120 / ep.gdpi; if (w < 1) w = 1;
            for (int k = 0; k < 8; k++) if (c & (0x80 >> k)) ep_rect(x, ep.y + k * 3, w + 1, 3);
            ep.gcol++;
            if (--ep.gleft <= 0){ ep.x += ep.gcol * 120 / ep.gdpi; ep.st = 0; }
            return;
        }
        case 4: if (!c) ep.st = 0; return;            // ESC D / ESC B: az do NUL
        case 5: if (--ep.gleft <= 0) ep.st = 0; return;   // ESC ( : preskocit data
    }
    switch (c){
        case 0x1b: ep.st = 1; break;
        case '\r': ep.x = ep.lmargin; break;
        case '\n': case 0x0b: ep_newline(ep.ls); break;
        case 0x0c: page_out(g_cfg.prn); ep.y = 0; ep.x = ep.lmargin; break;
        case '\t': { int t = ep_cellw() * 8; ep.x = ep.lmargin + ((ep.x - ep.lmargin) / t + 1) * t; break; }
        case 8: ep.x -= ep_cellw(); if (ep.x < ep.lmargin) ep.x = ep.lmargin; break;
        case 0x0e: ep.wide1 = 1; break;
        case 0x14: ep.wide1 = 0; break;
        case 0x0f: ep.cond = 1; break;
        case 0x12: ep.cond = 0; break;
        case 0x07: case 0x11: case 0x13: case 0x18: case 0x7f: case 0: break;
        default: if (c >= 32) ep_char(c); break;
    }
}
// stranka -> tiskarna. ROT: stranka otocena o 90° v pruzich (radek papiru = sloupec stranky,
// 180 dpi), horni okraj stranky vpravo jako u ZX "2x otoceny"; FIT: cela sirka 8" na 384 bodu.
static void page_out(int mode){
    if (!g_page || !g_page_h || g_ep_dry){
        if (g_page && g_page_h) memset(g_page, 0, (size_t)EP_W * EP_HMAX);
        g_page_h = g_page_xmax = 0; return;
    }
    if (mode == PRN_FIT){
        int H = g_page_h * 48 / 216 + 1;              // 216 -> 48 dpi, 120 -> 48 dpi
        uint8_t *rows = calloc((size_t)H + 40, PRN_W);
        if (!rows) return;
        for (int oy = 0; oy < H; oy++){
            int y0 = oy * 216 / 48, y1 = (oy + 1) * 216 / 48;
            for (int ox = 0; ox < 384; ox++){
                int x0 = ox * 5 / 2, x1 = (ox + 1) * 5 / 2, cnt = 0, tot = 0;
                for (int y = y0; y < y1 && y < EP_HMAX; y++)
                    for (int x = x0; x < x1; x++){ cnt += g_page[y * EP_W + x]; tot++; }
                if (cnt * 5 >= tot) rows[oy * PRN_W + (ox >> 3)] |= 0x80 >> (ox & 7);   // >= 20 % pokryti
            }
        }
        prn_write(rows, H + 40);
        free(rows);
    } else {
        // pruh = 460 radku stranky (384 bodu / 0.8333); delka pruhu = pouzita sirka * 1.5
        int len = (g_page_xmax + 13) * 3 / 2;
        int strips = (g_page_h + 459) / 460;
        int H = strips * (len + 24) + 16;
        uint8_t *rows = calloc((size_t)H, PRN_W);
        if (!rows) return;
        for (int s = 0; s < strips; s++){
            uint8_t *base = rows + (size_t)s * (len + 24) * PRN_W;
            if (s) for (int d = 0; d < 384; d += 8) base[4 * PRN_W + d / 8] = 0xF0;   // carkovany predel
            base += 12 * PRN_W;
            for (int r = 0; r < len; r++){
                int x = r * 2 / 3;
                if (x >= EP_W) break;
                for (int d = 0; d < 384; d++){
                    int y = s * 460 + (383 - d) * 6 / 5;
                    if (y >= g_page_h) continue;
                    int v = g_page[y * EP_W + x] | (y + 1 < EP_HMAX ? g_page[(y + 1) * EP_W + x] : 0);
                    if (v) base[r * PRN_W + (d >> 3)] |= 0x80 >> (d & 7);
                }
            }
        }
        prn_write(rows, H);
        free(rows);
    }
    memset(g_page, 0, (size_t)EP_W * EP_HMAX);
    g_page_h = 0; g_page_xmax = 0;
}
// vytiskne nasbirana data z LPT1 podle rezimu
static void lpt_flush(void){
    if (!g_lpt_n) return;
    int mode = g_cfg.prn;
    if (mode != PRN_TEXT){
        g_page = calloc(EP_W, EP_HMAX);
        if (!g_page) mode = PRN_TEXT;
    }
    if (mode == PRN_TEXT) prn_text(g_lpt, g_lpt_n);
    else {
        ep_reset();
        // AUTO: nejdriv zjistit, jestli jsou v datech grafiky; bez nich tisknout jako text
        if (mode == PRN_AUTO){
            g_ep_dry = 1;
            for (int i = 0; i < g_lpt_n; i++) ep_feed(g_lpt[i]);
            g_ep_dry = 0;
            int gfx = ep.gfx;
            memset(g_page, 0, (size_t)EP_W * EP_HMAX); g_page_h = g_page_xmax = 0;
            if (!gfx){ free(g_page); g_page = NULL; prn_text(g_lpt, g_lpt_n); g_lpt_n = 0; g_lpt_ff = 0; return; }
            ep_reset();
        }
        int save = g_cfg.prn;
        if (g_cfg.prn == PRN_AUTO) g_cfg.prn = PRN_ROT;
        for (int i = 0; i < g_lpt_n; i++) ep_feed(g_lpt[i]);
        page_out(g_cfg.prn);
        g_cfg.prn = save;
        free(g_page); g_page = NULL;
    }
    g_lpt_n = 0; g_lpt_ff = 0;
}
// tisk obrazovky: g_vga -> 384x288, odstiny sedi (Floyd-Steinberg); tmave pozadi se invertuje
static void print_screen(void){
    const int W = 384, H = 288;
    int16_t *lum = malloc(W * H * sizeof(int16_t));
    uint8_t *rows = calloc(H + 40, PRN_W);
    if (!lum || !rows){ free(lum); free(rows); return; }
    long sum = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++){
            color_t c = g_vga[(y * 5 / 3) * VGA_W + x * 5 / 3];
            int l = ((c >> 11) * 8 * 77 + ((c >> 5) & 63) * 4 * 150 + (c & 31) * 8 * 29) >> 8;
            lum[y * W + x] = l; sum += l;
        }
    int inv = sum / (W * H) < 110;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++){
            int v = lum[y * W + x]; if (inv) v = 255 - v;
            int dot = v < 128, e = v - (dot ? 0 : 255);
            if (dot) rows[y * PRN_W + (x >> 3)] |= 0x80 >> (x & 7);
            if (x + 1 < W) lum[y * W + x + 1] += e * 7 / 16;
            if (y + 1 < H){
                if (x > 0) lum[(y + 1) * W + x - 1] += e * 3 / 16;
                lum[(y + 1) * W + x] += e * 5 / 16;
                if (x + 1 < W) lum[(y + 1) * W + x + 1] += e / 16;
            }
        }
    prn_write(rows, H + 40);
    free(lum); free(rows);
}

// ================= zvuk =================
// Jadro generuje na pc_audio_rate (22050 nebo 44100): pcspk U8 mono, adlib S16 mono, sb16 S16 stereo.
// PAX chce 32000 mono. DSP otevreny NEblokujici: kdyz nestiha, vzorky zahodime - emulace nesmi stat.
// PAX DSP bere jen nasobky 4 B -> vzdy sudy pocet 16bit vzorku (driv tu emulace zamrzla navzdy).
static int g_dsp_fd = -1;
static uint64_t g_snd_last = 0;
static uint32_t g_rs_pos = 0;              // faze prevzorkovani 16.16
static void audio_open(void){
    int fd = open(DSP_PATH, O_WRONLY | O_NONBLOCK);
    if (fd < 0) fd = open("/dev/dsp", O_WRONLY | O_NONBLOCK);
    if (fd < 0){ perror("[SND] open dsp"); return; }
    int fmt = AFMT_S16_LE, ch = 1, rate = SND_RATE;
    ioctl(fd, SOUND_PCM_WRITE_BITS, &fmt);
    ioctl(fd, SOUND_PCM_WRITE_CHANNELS, &ch);
    ioctl(fd, SOUND_PCM_WRITE_RATE, &rate);
    printf("[SND] dsp fd=%d ch=%d rate=%d, jadro %d Hz, %s\n", fd, ch, rate, pc_audio_rate, SND_NAME[g_cfg.sound]); FL();
    g_dsp_fd = fd;
    g_snd_last = now_us();
    g_rs_pos = 0;
}
static void audio_close(void){ if (g_dsp_fd >= 0){ close(g_dsp_fd); g_dsp_fd = -1; } }
static void dsp_write(const int16_t *s, int n){
    const char *p = (const char *)s;
    int len = n * 2;
    uint64_t t0 = now_us();
    while (len > 0){
        int w = write(g_dsp_fd, p, len);
        if (w > 0){ len -= w; p += w; continue; }
        if (w < 0 && errno != EINTR && errno != EAGAIN){ printf("[SND] chyba %d -> zvuk vypnut\n", errno); FL(); audio_close(); return; }
        if (now_us() - t0 > 5000) return;            // DSP plny: zbytek zahodit
        usleep(500);
    }
}
static void audio_pump(void){
    if (g_dsp_fd < 0 || !g_pc) return;
    const int R = pc_audio_rate;
    uint64_t t = now_us();
    int n = (int)((t - g_snd_last) * R / 1000000);   // dluzne vzorky
    if (n < R / 100) return;                          // po 10 ms
    g_snd_last += (uint64_t)n * 1000000 / R;
    if (n > R / 10){ n = R / 10; g_snd_last = t; }    // zaostali jsme: nedohanet
    static int16_t mono[1024], st[2048], out[1024 + 2];
    static uint8_t u8[1024];
    static int carry = 0;                             // 1 = v out[0] ceka vzorek z minula
    int snd = g_cfg.sound;
    while (n > 0){
        int k = n > 1024 ? 1024 : n;
        n -= k;
        memset(mono, 0, k * 2);
        int any = 0;
        if (pcspk_get_active_out(g_pc->pcspk)){
            memset(u8, 0x80, k);
            pcspk_callback(g_pc->pcspk, u8, k);
            for (int i = 0; i < k; i++) mono[i] += ((int)u8[i] - 0x80) << 6;
            any = 1;
        }
        if (snd == SND_ADLIB || snd == SND_ALL){
            memset(st, 0, k * 2);
            adlib_callback(g_pc->adlib, (uint8_t *)st, k * 2);
            for (int i = 0; i < k; i++) mono[i] += st[i] / 2;
            any = 1;
        }
        if (snd == SND_SB || snd == SND_ALL){
            memset(st, 0, k * 4);
            sb16_audio_callback(g_pc->sb16, (uint8_t *)st, k * 4);
            for (int i = 0; i < k; i++) mono[i] += (st[2*i] + st[2*i+1]) / 4;
            any = 1;
        }
        if (!any){ g_rs_pos = 0; continue; }
        const uint32_t step = (uint32_t)(((uint64_t)R << 16) / SND_RATE);
        int m = carry;
        while ((g_rs_pos >> 16) < (uint32_t)k && m < 1024){
            int v = mono[g_rs_pos >> 16] * g_cfg.volume / 100;
            out[m++] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
            g_rs_pos += step;
        }
        g_rs_pos -= (uint32_t)k << 16;
        int even = m & ~1;
        if (even) dsp_write(out, even);
        if (g_dsp_fd < 0) return;
        carry = m & 1;
        if (carry) out[0] = out[m - 1];
    }
}

// ================= SD karta (jako GBAdev/gba.c, AI/zx/zx.c) =================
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
#ifndef PC_HOSTTEST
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
    mkdir(SD_PC, 0777);
    printf("[SD] karta v %s, obrazy v %s\n", SD_DIR, SD_PC); FL();
#endif
}

// ================= menu (seznam radku s rolovanim, pinpad / dotyk / OTG) =================
#define MROW_H 14
static void canvas_begin(const char *title){
    memset(g_canvas, 0, sizeof(g_canvas));
    fill_rect(0, 0, VW, 12, COL_TIT);
    draw_text(2, 2, title, COL_SEL, VW / 8 - 1);
}
// vraci index radku (OK/tuk), -1 = zpet; *lr = -1/+1 (sipky / < a 0)
static int menu_list(const char *title, const char **rows, int n, int *cur, int *lr,
                     const char **help, int nhelp, int dim_bg){
    *lr = 0;
    for (;;){
        int vis = (VH - 16 - nhelp * 10) / MROW_H;
        int top = *cur - vis + 1; if (top < 0) top = 0;
        input_pump();
        int nv;
        while ((nv = nav_next()) != NAV_NONE){
            if (nv == NAV_BACK) return -1;
            if (nv == NAV_UP)   *cur = (*cur + n - 1) % n;
            if (nv == NAV_DOWN) *cur = (*cur + 1) % n;
            if (nv == NAV_LEFT || nv == NAV_LT){ *lr = -1; return *cur; }
            if (nv == NAV_RIGHT){ *lr = 1; return *cur; }
            if (nv == NAV_OK) return *cur;
            if (nv == NAV_TAP){
                int r = (g_tap_y - 14) / MROW_H;
                if (g_tap_y >= 14 && r >= 0 && r < vis && top + r < n){
                    *cur = top + r;
                    if (g_tap_x < 40){ *lr = -1; }          // levy okraj = zmena dolu
                    return *cur;
                }
            }
        }
        if (dim_bg){ render_pic(); dim_rect(0, 0, VW, VH); fill_rect(0, 0, VW, 12, COL_TIT); draw_text(2, 2, title, COL_SEL, VW / 8 - 1); }
        else canvas_begin(title);
        for (int i = 0; i < vis && top + i < n; i++){
            int y = 14 + i * MROW_H, sel = (top + i == *cur);
            if (sel){ fill_rect(0, y, VW, MROW_H - 1, COL_BAR); draw_text(2, y + 3, ">", COL_SEL, 1); }
            draw_text(12, y + 3, rows[top + i], sel ? COL_SEL : COL_TXT, VW / 8 - 2);
        }
        for (int i = 0; i < nhelp; i++)
            draw_text(2, VH - 10 * (nhelp - i), help[i], COL_HELP, VW / 8);
        canvas_present();
        usleep(20000);
    }
}
static void show_msg(const char *title, const char *msg){
    canvas_begin(title);
    draw_text(4, 30, msg, COL_SEL, VW / 8 - 1);
    canvas_present();
}

// ---- prohlizec souboru (obrazy disku), slozky + karta + XT obrazy ----
#define MAX_ENT 256
static struct ent { char name[96]; char isdir; } g_ent[MAX_ENT];
static int g_nent;
static int ent_cmp(const void *a, const void *b){
    const struct ent *x = a, *y = b;
    if (x->isdir != y->isdir) return y->isdir - x->isdir;
    return strcasecmp(x->name, y->name);
}
static int is_img(const char *n){
    static const char *ext[] = { ".img", ".ima", ".iso", ".vhd", ".flp", ".dsk", ".bin", NULL };
    const char *e = strrchr(n, '.');
    if (!e) return 0;
    for (int i = 0; ext[i]; i++) if (!strcasecmp(e, ext[i])) return 1;
    return 0;
}
static void ent_add(const char *name, int isdir){
    if (g_nent >= MAX_ENT) return;
    snprintf(g_ent[g_nent].name, sizeof(g_ent[0].name), "%s", name);
    g_ent[g_nent].isdir = isdir;
    g_nent++;
}
static int scan_dir(const char *dir){
    g_nent = 0;
    DIR *d = opendir(dir);
    if (!d) return -1;
    if (strcmp(dir, "/")) ent_add("..", 1);
    int skip = g_nent;
    // zastupci: karta a obrazy XT emulatoru (jmeno zacinajici '/' = absolutni cesta)
    if (access(SD_PC, F_OK) == 0 && strcmp(dir, SD_PC)) ent_add(SD_PC, 1);
    if (!strncmp(dir, SD_DIR, strlen(SD_DIR)) && access(PC_HOME, F_OK) == 0) ent_add(PC_HOME, 1);   // z karty zpet do pameti PAX
    if (strcmp(dir, XT_DIR)) ent_add(XT_DIR, 1);
    int fixed = g_nent;
    struct dirent *de;
    while ((de = readdir(d)) && g_nent < MAX_ENT){
        if (de->d_name[0] == '.') continue;
        if (strlen(de->d_name) >= sizeof(g_ent[0].name)) continue;
        char path[400]; struct stat st;
        snprintf(path, sizeof(path), "%s/%s", strcmp(dir, "/") ? dir : "", de->d_name);
        if (stat(path, &st) != 0) continue;
        int isdir = S_ISDIR(st.st_mode);
        if (!isdir && !is_img(de->d_name)) continue;
        ent_add(de->d_name, isdir);
    }
    closedir(d);
    (void)skip;
    qsort(g_ent + fixed, g_nent - fixed, sizeof(g_ent[0]), ent_cmp);
    return 0;
}
// Vybere soubor. Vraci 1 a plnou cestu v 'out', 0 = zpet, 2 = "zadny" (vysunout).
static int browse(const char *title, char *out, size_t osz){
    char dir[PATHLEN];
    snprintf(dir, sizeof(dir), "%s", g_cfg.dir);
    if (scan_dir(dir) < 0){ snprintf(dir, sizeof(dir), "%s", XT_DIR); scan_dir(dir); }
    static const char *help[] = { "5/Green=open X=back", "< = none (eject)" };
    char rowbuf[MAX_ENT][104];
    const char *rows[MAX_ENT];
    int cur = 0;
    input_flush();
    for (;;){
        for (int i = 0; i < g_nent; i++){
            const struct ent *e = &g_ent[i];
            if (!strcmp(e->name, SD_PC)) snprintf(rowbuf[i], sizeof(rowbuf[i]), "[SD card]");
            else if (!strcmp(e->name, XT_DIR)) snprintf(rowbuf[i], sizeof(rowbuf[i]), "[XT images]");
            else if (!strcmp(e->name, PC_HOME)) snprintf(rowbuf[i], sizeof(rowbuf[i]), "[PAXfs]");
            else snprintf(rowbuf[i], sizeof(rowbuf[i]), e->isdir ? "[%s]" : "%s", e->name);
            rows[i] = rowbuf[i];
        }
        char t[64]; snprintf(t, sizeof(t), "%s %s", title, dir);
        int lr, r = menu_list(t, rows, g_nent ? g_nent : 1, &cur, &lr, help, 2, 0);
        if (r < 0) return 0;
        if (lr < 0) return 2;
        if (lr > 0 || !g_nent) continue;
        const struct ent *e = &g_ent[r];
        char path[PATHLEN];
        if (!strcmp(e->name, "..")){
            char *sl = strrchr(dir, '/');
            if (sl == dir) dir[1] = 0; else if (sl) *sl = 0;
            scan_dir(dir); cur = 0; continue;
        }
        if (e->name[0] == '/') snprintf(path, sizeof(path), "%s", e->name);
        else snprintf(path, sizeof(path), "%s/%s", strcmp(dir, "/") ? dir : "", e->name);
        if (e->isdir){
            if (scan_dir(path) == 0){ snprintf(dir, sizeof(dir), "%s", path); cur = 0; }
            else scan_dir(dir);
            continue;
        }
        snprintf(out, osz, "%s", path);
        snprintf(g_cfg.dir, PATHLEN, "%s", dir);
        return 1;
    }
}
static void pick_image(const char *title, char *img){
    char p[PATHLEN];
    int r = browse(title, p, sizeof(p));
    if (r == 1) snprintf(img, PATHLEN, "%s", p);
    if (r == 2) img[0] = 0;
}

// vyber PC klavesy (pro nastaveni mapovani). Vraci scankod, 0 = zadna, -1 = zruseno
static int osk_pick(uint8_t cur){
    int r = 2, c = 0;
    for (int rr = 0; rr < OSK_ROWS; rr++) for (int cc = 0; cc < OSK_COLS; cc++)
        if (cur && OSK[rr][cc].sc == cur){ r = rr; c = cc; }
    input_flush();
    int save_top = g_osk_top; g_osk_top = 0;
    int res = -2;
    while (res == -2){
        input_pump();
        int nv;
        while ((nv = nav_next()) != NAV_NONE && res == -2){
            if (nv == NAV_BACK) res = -1;
            else if (nv == NAV_OK) res = OSK[r][c].sc;
            else if (nv == NAV_LT) res = 0;
            else if (nv == NAV_TAP){ int rr, cc; if (osk_hit(g_tap_x, g_tap_y, &rr, &cc)) res = OSK[rr][cc].sc; }
            else if (nv >= NAV_UP && nv <= NAV_RIGHT) osk_move(&r, &c, nv);
        }
        canvas_begin("PICK PC KEY / MOUSE");
        draw_text(4, 20, "arrows+5/Green or tap", COL_TXT, VW / 8);
        draw_text(4, 32, "< = none, X = cancel", COL_TXT, VW / 8);
        osk_draw(r, c, 1);
        canvas_present();
        usleep(20000);
    }
    g_osk_top = save_top;
    return res;
}
// nastaveni klaves aktualniho profilu
static void key_settings(void){
    static int cur = 0;
    char lines[NPK + 3][48];
    const char *rows[NPK + 3];
    const char *help[] = { "5/Green=change  X=back", "FUNC and X are fixed" };
    input_flush();
    for (;;){
        snprintf(lines[0], 48, "Profil: < %d %s >", g_cfg.profile + 1, g_cfg.name[g_cfg.profile]);
        for (int k = 0; k < NPK; k++)
            snprintf(lines[1 + k], 48, "PAX %-5s -> %s", PK_NAME[k], pc_key_name(g_cfg.map[g_cfg.profile][k]));
        snprintf(lines[NPK + 1], 48, "Reset profile to default");
        snprintf(lines[NPK + 2], 48, "Back");
        for (int i = 0; i < NPK + 3; i++) rows[i] = lines[i];
        int lr, r = menu_list("KEYS (profile)", rows, NPK + 3, &cur, &lr, help, 2, 0);
        if (r < 0 || r == NPK + 2) break;
        if (r == 0){ g_cfg.profile = (g_cfg.profile + (lr < 0 ? NPROF - 1 : 1)) % NPROF; continue; }
        if (r == NPK + 1){ cfg_profile_default(g_cfg.profile); continue; }
        int sc = osk_pick(g_cfg.map[g_cfg.profile][r - 1]);
        if (sc >= 0) g_cfg.map[g_cfg.profile][r - 1] = sc;
        input_flush();
    }
    cfg_save();
    input_flush();
}

static const char *ROT_NAME[4] = { "landscape flip", "portrait", "landscape", "portrait flip" };
static const int   ROT_NEXT[4] = { 2, 3, 1, 0 };
static const int   ROT_PREV[4] = { 3, 2, 0, 1 };
static void rot_change(int lr){
    g_cfg.rot = lr < 0 ? ROT_PREV[g_cfg.rot] : ROT_NEXT[g_cfg.rot];
    fb_clear();
}

// Hlavni menu pred startem. Vraci 1 = start, 0 = konec.
static int main_menu(void){
    enum { R_START, R_C, R_A, R_D, R_PROF, R_KEYS, R_ROT, R_VIEW, R_TOUCH, R_SND, R_RATE, R_VOL, R_PRNM, R_CPU, R_TIME, R_MEM, R_QUIT, NROWS };
    static int cur = 0;
    char l[NROWS][64];
    const char *rows[NROWS];
    char h1[48], h2[48];
    const char *help[] = { h1, h2 };
    check_free_space();
    for (;;){
        snprintf(l[R_START], 64, "START");
        snprintf(l[R_C], 64, "C: %s", g_cfg.imgC[0] ? base_name(g_cfg.imgC) : "(none)");
        snprintf(l[R_A], 64, "A: %s", g_cfg.imgA[0] ? base_name(g_cfg.imgA) : "(none)");
        snprintf(l[R_D], 64, "CD: %s", g_cfg.imgD[0] ? base_name(g_cfg.imgD) : "(none)");
        snprintf(l[R_PROF], 64, "Key profile: < %s >", g_cfg.name[g_cfg.profile]);
        snprintf(l[R_KEYS], 64, "Key settings...");
        snprintf(l[R_ROT], 64, "Screen: < %s >", ROT_NAME[g_cfg.rot]);
        snprintf(l[R_VIEW], 64, "View: < %s >", g_cfg.view == VIEW_ZOOM ? "ZOOM 1:1" : "fit");
        snprintf(l[R_TOUCH], 64, "Touch: < %s >", g_cfg.touch == TOUCH_ABS ? "direct point" : "touchpad");
        snprintf(l[R_SND], 64, "Sound: < %s >", SND_NAME[g_cfg.sound]);
        snprintf(l[R_RATE], 64, "Sound quality: < %d kHz >", g_cfg.rate / 1000);
        snprintf(l[R_VOL], 64, "Volume: < %d%% >", g_cfg.volume);
        snprintf(l[R_PRNM], 64, "Printer: < %s >", PRN_NAME[g_cfg.prn % NPRN]);
        snprintf(l[R_CPU], 64, "CPU: < %s >", g_cfg.cpu_gen == 3 ? "386" : "486");
        snprintf(l[R_TIME], 64, "Timing: < %s >", g_cfg.realtime ? "real time" : "adaptive");
        snprintf(l[R_MEM], 64, "RAM: < %d MB >", MEM_MB[g_cfg.mem]);
        snprintf(l[R_QUIT], 64, "Quit");
        for (int i = 0; i < NROWS; i++) rows[i] = l[i];
        bt_pump();                                  // aktualni stav BT do radku menu
        snprintf(h1, sizeof(h1), "OTG: %s  BT: %s", g_otg_info, g_bt_info);
        snprintf(h2, sizeof(h2), "Free /data: %d MB", g_free_mb);
        int lr, r = menu_list("PC 386 (tiny386) " PC_VERSION, rows, NROWS, &cur, &lr, help, 2, 0);
        int d = lr < 0 ? -1 : 1;
        switch (r){
            case -1: case R_QUIT: cfg_save(); return 0;
            case R_START: if (!lr){ cfg_save(); return 1; } break;
            case R_C: if (lr < 0) g_cfg.imgC[0] = 0; else pick_image("C:", g_cfg.imgC); break;
            case R_A: if (lr < 0) g_cfg.imgA[0] = 0; else pick_image("A:", g_cfg.imgA); break;
            case R_D: if (lr < 0) g_cfg.imgD[0] = 0; else pick_image("CD:", g_cfg.imgD); break;
            case R_PROF:  g_cfg.profile = (g_cfg.profile + NPROF + d) % NPROF; break;
            case R_KEYS:  key_settings(); break;
            case R_ROT:   rot_change(lr); break;
            case R_VIEW:  g_cfg.view = !g_cfg.view; break;
            case R_TOUCH: g_cfg.touch = !g_cfg.touch; break;
            case R_SND:   g_cfg.sound = (g_cfg.sound + NSND + d) % NSND; break;
            case R_RATE:  g_cfg.rate = g_cfg.rate == 22050 ? 44100 : 22050; break;
            case R_VOL:   g_cfg.volume += d * 10;
                          if (g_cfg.volume < 0) g_cfg.volume = 0;
                          if (g_cfg.volume > 200) g_cfg.volume = 200; break;
            case R_PRNM:  g_cfg.prn = (g_cfg.prn + NPRN + d) % NPRN; break;
            case R_CPU:   g_cfg.cpu_gen = g_cfg.cpu_gen == 3 ? 4 : 3; break;
            case R_TIME:  g_cfg.realtime = !g_cfg.realtime; break;
            case R_MEM:   g_cfg.mem = (g_cfg.mem + NMEM + d) % NMEM; break;
        }
        cfg_save();
    }
}

// Menu behem emulace (X / F12). Vraci 1 = pokracovat, 0 = konec emulace.
static int pause_menu(void){
    enum { R_CONT, R_VIEW, R_ROT, R_TOUCH, R_OSK, R_PROF, R_KEYS, R_A, R_SYNC, R_PRN, R_PRNM, R_CAD, R_SND, R_VOL, R_QUIT, NROWS };
    static int cur = 0;
    char l[NROWS][64];
    const char *rows[NROWS];
    const char *help[] = { "X = continue" };
    pc_release_all();
    pk_release_all();
    audio_close();
    uint64_t t0 = now_us();
    g_menu_mode = 1;
    input_flush();
    int result = -1;
    while (result < 0){
        snprintf(l[R_CONT], 64, "Continue");
        snprintf(l[R_VIEW], 64, "View: < %s >", g_cfg.view == VIEW_ZOOM ? "ZOOM 1:1" : "fit");
        snprintf(l[R_ROT], 64, "Screen: < %s >", ROT_NAME[g_cfg.rot]);
        snprintf(l[R_TOUCH], 64, "Touch: < %s >", g_cfg.touch == TOUCH_ABS ? "direct point" : "touchpad");
        snprintf(l[R_OSK], 64, "Keyboard: %s", g_osk_on ? "hide" : "show");
        snprintf(l[R_PROF], 64, "Key profile: < %s >", g_cfg.name[g_cfg.profile]);
        snprintf(l[R_KEYS], 64, "Key settings...");
        snprintf(l[R_A], 64, "Change A: %s", g_cfg.imgA[0] ? base_name(g_cfg.imgA) : "(none)");
        snprintf(l[R_SYNC], 64, "Re-sync mouse (corner)");
        snprintf(l[R_PRN], 64, "Print screen");
        snprintf(l[R_PRNM], 64, "Printer: < %s >", PRN_NAME[g_cfg.prn % NPRN]);
        snprintf(l[R_CAD], 64, "Ctrl+Alt+Del");
        snprintf(l[R_SND], 64, "Sound: < %s >", SND_NAME[g_cfg.sound]);
        snprintf(l[R_VOL], 64, "Volume: < %d%% >", g_cfg.volume);
        snprintf(l[R_QUIT], 64, "Quit emulator");
        for (int i = 0; i < NROWS; i++) rows[i] = l[i];
        int lr, r = menu_list("PAUSE", rows, NROWS, &cur, &lr, help, 1, 1);
        int d = lr < 0 ? -1 : 1;
        switch (r){
            case -1: case R_CONT: result = 1; break;
            case R_VIEW:  g_cfg.view = !g_cfg.view; break;
            case R_ROT:   rot_change(lr); break;
            case R_TOUCH: g_cfg.touch = !g_cfg.touch; break;
            case R_OSK:   g_osk_on = !g_osk_on; result = 1; break;
            case R_PROF:  g_cfg.profile = (g_cfg.profile + NPROF + d) % NPROF; break;
            case R_KEYS:  key_settings(); break;
            case R_A: {
                char old[PATHLEN]; snprintf(old, sizeof(old), "%s", g_cfg.imgA);
                pick_image("A:", g_cfg.imgA);
                if (strcmp(old, g_cfg.imgA)){
                    int rr = emulink_attach_floppy(g_pc->emulink, 0, g_cfg.imgA[0] ? g_cfg.imgA : NULL);
                    printf("[FDD] A: %s -> %d\n", g_cfg.imgA[0] ? g_cfg.imgA : "vysunuto", rr); FL();
                    result = 1;
                }
                break;
            }
            case R_SYNC:  mouse_sync(); result = 1; break;
            case R_PRN:   show_msg("PRINT", "Printing screen..."); print_screen(); break;
            case R_PRNM:  g_cfg.prn = (g_cfg.prn + NPRN + d) % NPRN; break;
            case R_CAD:
                ps2_put_keycode(g_pc->kbd, 1, 0x1D); ps2_put_keycode(g_pc->kbd, 1, 0x38); ps2_put_keycode(g_pc->kbd, 1, 0x53);
                ps2_put_keycode(g_pc->kbd, 0, 0x53); ps2_put_keycode(g_pc->kbd, 0, 0x38); ps2_put_keycode(g_pc->kbd, 0, 0x1D);
                result = 1; break;
            case R_SND:   g_cfg.sound = (g_cfg.sound + NSND + d) % NSND; break;
            case R_VOL:   g_cfg.volume += d * 10;
                          if (g_cfg.volume < 0) g_cfg.volume = 0;
                          if (g_cfg.volume > 200) g_cfg.volume = 200; break;
            case R_QUIT:  result = 0; break;
        }
    }
    cfg_save();
    input_flush();
    g_menu_mode = 0;
    fb_clear();
    uint64_t pause = now_us() - t0;
    g_paused_us += pause;                       // casovace PC po dobu menu stoji
    if (g_cfg.sound != SND_OFF) audio_open();
    return result;
}

// ================= skladani snimku =================
static void present_frame(int full){
    int pw, ph; pic_rect(&pw, &ph);
    if (g_emu_dirty) fit_update();
    render_pic();
    if (PORTRAIT){
        if (g_osk_on) osk_draw(-1, -1, 0);
        else if (full){
            fill_rect(0, PANEL_Y, VW, VH - PANEL_Y, rgb565(16,16,24));
            draw_text(4, PANEL_Y + 6, "touchpad", rgb565(90,90,120), 30);
            draw_text(4, PANEL_Y + 18, g_cfg.view == VIEW_ZOOM ? "ZOOM: drag=mouse+view" : "tap=click hold=R 2xtap=drag", rgb565(90,90,120), 30);
            const char *lab[3] = { "LEFT", "RIGHT", "KEYB" };
            for (int i = 0; i < 3; i++){
                int x = i * VW / 3, w = VW / 3;
                fill_rect(x + 2, BTN_Y + 2, w - 4, 24, rgb565(50,50,90));
                draw_text(x + (w - (int)strlen(lab[i]) * 8) / 2, BTN_Y + 10, lab[i], COL_TXT, 6);
            }
        }
        blit_region(0, 0, VW, (g_osk_on || full) ? VH : ph);
    } else {
        if (g_osk_on){ int x, y, w, h; osk_rect(&x, &y, &w, &h); (void)x; (void)w; (void)h; osk_draw(g_osk_r, g_osk_c, 0); }
        canvas_present();
    }
}

#ifdef PC_HOSTTEST
// Test na PC (x86): od PC_HOSTTEST_TYPE_AT s napise PC_HOSTTEST_CMD, po PC_HOSTTEST s ulozi
// virtualni obrazovku (to, co uvidi uzivatel) do hosttest.ppm.
#ifndef PC_HOSTTEST_CMD
#define PC_HOSTTEST_CMD "ver\r"
#endif
#ifndef PC_HOSTTEST_TYPE_AT
#define PC_HOSTTEST_TYPE_AT 8
#endif
static uint8_t ascii_sc(char ch){
    static const char *ROWS = "qwertyuiop\0\0\0\0asdfghjkl\0\0\0\0\0zxcvbnm";
    if (ch >= 'a' && ch <= 'z') for (int i = 0; ROWS[i] || i < 40; i++) if (ROWS[i] == ch) return 0x10 + i;
    if (ch >= '1' && ch <= '9') return 0x02 + ch - '1';
    switch (ch){ case '0': return 0x0B; case ' ': return 0x39; case '\r': return 0x1C;
                 case '\\': return 0x2B; case '.': return 0x34; case '-': return 0x0C; case ':': return 0x27; }
    return 0;
}
static int hosttest_tick(uint64_t t){
    static uint64_t t0 = 0; static int step = 0;
    static const char CMD[] = PC_HOSTTEST_CMD;
    if (!t0) t0 = t;
    uint64_t el = t - t0;
    int n = (int)sizeof(CMD) - 1;
#ifndef PC_HOSTTEST_KEY_MS
#define PC_HOSTTEST_KEY_MS 150
#endif
    if (step < 2 * n && el > (uint64_t)PC_HOSTTEST_TYPE_AT * 1000 + (uint64_t)(step / 2) * PC_HOSTTEST_KEY_MS + (step & 1) * 150){
        uint8_t sc = ascii_sc(CMD[step / 2]);
        if (step & 1) pc_up(sc); else pc_down(sc);
        step++;
    }
    if (el < (uint64_t)PC_HOSTTEST * 1000) return 0;
    present_frame(1);
    FILE *f = fopen("hosttest.ppm", "wb");
    fprintf(f, "P6 %d %d 255\n", VW, VH);
    for (int i = 0; i < VW * VH; i++){
        color_t c = g_canvas[i];
        fputc((c >> 8) & 0xF8, f); fputc((c >> 3) & 0xFC, f); fputc((c << 3) & 0xF8, f);
    }
    fclose(f);
    printf("[TEST] LPT %d B: %.*s\n", g_lpt_n, g_lpt_n > 200 ? 200 : g_lpt_n, (char *)g_lpt);
    if (g_lpt_n) lpt_flush();
    printf("[TEST] hosttest.ppm ulozen\n"); FL();
    return 1;
}
#endif

// ================= emulace =================
static void mem_info(int *rss, int *mfree);
// Obraz z konfigurace neexistuje (napr. presunut z /data na SD): najdi stejne jmeno
// (bez ohledu na velikost pismen) v SD_PC a v DIR_APP, jinak disk vypust (emulator nesmi skoncit).
static void fix_image_path(const char *drv, char *p){
    if (!p[0] || access(p, R_OK) == 0) return;
    const char *b = strrchr(p, '/'); b = b ? b + 1 : p;
    char base[PATHLEN]; snprintf(base, sizeof base, "%s", b);
    const char *dirs[2] = { SD_PC, DIR_APP };
    for (int d = 0; d < 2; d++){
        DIR *dp = opendir(dirs[d]); if (!dp) continue;
        struct dirent *e;
        while ((e = readdir(dp))){
            if (strcasecmp(e->d_name, base)) continue;
            char np[PATHLEN]; int l = strlen(dirs[d]);
            snprintf(np, sizeof np, "%s%s%s", dirs[d], (l && dirs[d][l-1] == '/') ? "" : "/", e->d_name);
            if (access(np, R_OK) == 0){
                printf("[IMG] %s %s nenalezen -> %s\n", drv, p, np); FL();
                snprintf(p, PATHLEN, "%s", np);
                closedir(dp); return;
            }
        }
        closedir(dp);
    }
    printf("[IMG] %s %s nenalezen -> vypusten\n", drv, p); FL();
    p[0] = 0;
}
static void run_pc(void){
    PCConfig conf;
    memset(&conf, 0, sizeof(conf));
    conf.bios = BIOS_PATH;
    conf.vga_bios = VROM_PATH;
    conf.mem_size = (long)MEM_MB[g_cfg.mem] * 1024 * 1024;
    conf.vga_mem_size = 256 * 1024;      // VGA 640x480x16 staci
    conf.width = VGA_W;
    conf.height = VGA_H;
    conf.cpu_gen = g_cfg.cpu_gen;
    conf.fpu = 0;                        // PAX nema FPU; Win 3.1 ji nepotrebuje
    conf.fill_cmos = 1;
    conf.vga_force_8dm = 1;              // text 640 px siroky
    fix_image_path("C:", g_cfg.imgC);
    fix_image_path("CD:", g_cfg.imgD);
    fix_image_path("A:", g_cfg.imgA);
    if (g_cfg.imgC[0]) conf.disks[0] = g_cfg.imgC;
    if (g_cfg.imgD[0]){ conf.disks[1] = g_cfg.imgD; conf.iscd[1] = 1; }
    if (g_cfg.imgA[0]) conf.fdd[0] = g_cfg.imgA;
    pc_audio_rate = g_cfg.rate;
    vmm_reset(); cpui386_vmport = vmport_cb;     // absolutni mys pro VBADOS (VBMOUSE)
    ps2_mouse_maxstep = 0;               // puvodni PS/2 (velke pakety); zrychleni vypnute ve WIN.INI (MouseSpeed=0)
    g_vclock_on = !g_cfg.realtime;
    pc_lpt_putc = lpt_putc;
    printf("[PC] RAM %d MB, CPU %d86, C:=%s A:=%s CD=%s, zvuk %s %d Hz\n", MEM_MB[g_cfg.mem], g_cfg.cpu_gen,
           conf.disks[0] ? conf.disks[0] : "-", conf.fdd[0] ? conf.fdd[0] : "-",
           conf.disks[1] ? conf.disks[1] : "-", SND_NAME[g_cfg.sound], pc_audio_rate); FL();

    memset(g_vga, 0, sizeof(g_vga));
    memset(g_fit, 0, sizeof(g_fit));
    PC *pc = pc_new(redraw, NULL, (u8 *)g_vga, &conf);
    if (!pc){ printf("[PC] CHYBA: pc_new\n"); FL(); return; }
    load_bios_and_reset(pc);
    pc->boot_start_time = get_uticks();
    g_pc = pc;

    memset(g_pc_down_at, 0, sizeof(g_pc_down_at));
    memset(g_pc_up_at, 0, sizeof(g_pc_up_at));
    memset(g_pk_active, 0, sizeof(g_pk_active));
    g_ms_buttons = 0; g_ms_move_since = 0;
    g_osk_on = 0; g_osk_held = 0; memset(g_osk_sticky, 0, sizeof(g_osk_sticky));
    if (g_cfg.sound != SND_OFF) audio_open();
    g_menu_mode = 0;
    input_flush();
    fb_clear();
    present_frame(1);

    uint64_t last_poll = 0, steps = 0, stat_t = now_ms(), last_refresh = 0, last_present = 0;
    uint64_t p_cpu = 0, p_vga = 0, p_ui = 0;
    int running = 1, full = 1, last_osk = 0;
    int last_mx = g_mx, last_my = g_my;
    while (running && pc->shutdown_state != 8){
        uint64_t q0 = now_us();
        pc_step(pc);
        ps2_mouse_pump(pc->mouse);              // dalsi maly paket mysi, az Windows precte predchozi
        vmm_pump();                             // absolutni mys: poslední poloha se musi dorucit
        uint64_t q1 = now_us();
#ifdef PC_HOSTTEST_SLOW_US
        { static uint64_t t_start = 0; if (!t_start) t_start = now_ms();
#ifdef PC_HOSTTEST_SLOW_AFTER
          if (now_ms() - t_start > PC_HOSTTEST_SLOW_AFTER)
#endif
          usleep(PC_HOSTTEST_SLOW_US); }              // test: pomaly CPU jako PAX
#endif
        if (g_vclock_on) vclock_step();
        // jako pc_vga_step(), ale kresli nejvys jednou za FRAME_US (vga_refresh je na PAXu drahy)
        if (vga_step(pc->vga) && q1 - last_refresh >= FRAME_US){
            last_refresh = q1;
            vga_refresh(pc->vga, pc->redraw, pc->redraw_data, pc->full_update != 0);
            if (pc->full_update == 2) pc->full_update = 0;
        }
        uint64_t q2 = now_us();
        steps++;
        p_cpu += q1 - q0; p_vga += q2 - q1;

        uint64_t t = q2 / 1000;
        if (t - last_poll < 5) continue;      // vstup, zvuk a obraz staci kazdych 5 ms
        last_poll = t;
        audio_pump();
        input_pump();
        touch_tick();
        if (g_req_osk){ g_req_osk = 0; g_osk_on = !g_osk_on; full = 1; }
        if (g_req_menu){
            g_req_menu = 0;
            if (!pause_menu()) running = 0;
            full = 1;
            g_menu_mode = 0;
        }
        pc_keys_tick();
        if (g_lpt_n && (g_lpt_ff || t - g_lpt_last > 2000 || g_lpt_n > (int)sizeof(g_lpt) * 3 / 4)) lpt_flush();
#ifdef PC_HOSTTEST
        if (hosttest_tick(t)) running = 0;
#endif
        if (g_osk_on != last_osk){ last_osk = g_osk_on; full = 1; fb_clear(); }
        int moved = (g_cfg.view == VIEW_ZOOM) && (g_mx != last_mx || g_my != last_my);
        if ((g_emu_dirty || g_osk_on || moved || full) && t - last_present >= 33){
            last_present = t;
            present_frame(full);
            g_emu_dirty = 0; full = 0;
            last_mx = g_mx; last_my = g_my;
        }
        p_ui += now_us() - q2;
        if (t - stat_t >= 5000){
            int rss, mfree; mem_info(&rss, &mfree);
            printf("[PERF] ms/5s: cpu=%llu vga=%llu ui+zvuk=%llu, kroku %llu, snimku %llu, rss %d kB, volno %d kB\n",
                   (unsigned long long)(p_cpu / 1000), (unsigned long long)(p_vga / 1000),
                   (unsigned long long)(p_ui / 1000), (unsigned long long)steps,
                   (unsigned long long)g_perf_frames, rss, mfree); FL();
            stat_t = t; steps = 0; g_perf_frames = 0;
            p_cpu = p_vga = p_ui = 0;
        }
    }

    pc_release_all();
    if (g_lpt_n) lpt_flush();
    g_pc = NULL;
    audio_close();
    printf("[PC] konec emulace (shutdown_state=%d)\n", pc->shutdown_state); FL();
    // pc_new nema protejsek pro uvolneni; po ukonceni emulace se konci cely slot
}

// ---- log do souboru (tee) + vypis pri padu: pc, lr a /proc/self/maps ----
#define LOG_PATH "/data/app/MAINAPP/pc386.log"
static void crash_handler(int sig, siginfo_t *si, void *uc){
    char buf[160]; int n;
#if defined(__arm__)
    ucontext_t *u = (ucontext_t *)uc;
    n = snprintf(buf, sizeof(buf), "\n[CRASH] signal %d addr=%p pc=0x%08lx lr=0x%08lx\n", sig, si->si_addr,
                 (unsigned long)u->uc_mcontext.arm_pc, (unsigned long)u->uc_mcontext.arm_lr);
#else
    (void)uc;
    n = snprintf(buf, sizeof(buf), "\n[CRASH] signal %d addr=%p\n", sig, si->si_addr);
#endif
    write(1, buf, n);
    int mf = open("/proc/self/maps", O_RDONLY);
    if (mf >= 0){ static char mb[16384]; int r; while ((r = read(mf, mb, sizeof(mb))) > 0) write(1, mb, r); close(mf); }
    usleep(300000);                                   // tee potomek at stihne zapsat
    _exit(42);
}
static void exit_log(void){ printf("[EXIT] exit() volano\n"); FL(); }
static void crash_arm(void){
    // vlastni zasobnik pro handler: i pretečeni zasobniku se zapise do logu
    static char altstack[65536];
    stack_t ss; ss.ss_sp = altstack; ss.ss_size = sizeof(altstack); ss.ss_flags = 0;
    sigaltstack(&ss, NULL);
    struct sigaction sa; memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = crash_handler; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGILL, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL); sigaction(SIGFPE, &sa, NULL); sigaction(SIGABRT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL); sigaction(SIGHUP, &sa, NULL); sigaction(SIGINT, &sa, NULL);
    sigaction(SIGQUIT, &sa, NULL); sigaction(SIGXCPU, &sa, NULL); sigaction(SIGUSR1, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);                         // log/konzole nesmi emulator tise zabit
    atexit(exit_log);
}
// pamet pro log: VmRSS procesu a MemFree systemu (kB)
static void mem_info(int *rss, int *mfree){
    char line[128]; FILE *f;
    *rss = *mfree = -1;
    if ((f = fopen("/proc/self/status", "r"))){ while (fgets(line, sizeof(line), f)) if (!strncmp(line, "VmRSS:", 6)) *rss = atoi(line + 6); fclose(f); }
    if ((f = fopen("/proc/meminfo", "r"))){ while (fgets(line, sizeof(line), f)) if (!strncmp(line, "MemFree:", 8)) *mfree = atoi(line + 8); fclose(f); }
}
static void log_open(void){
#ifndef PC_HOSTTEST
    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return;
    int pfd[2], con = dup(1);
    if (con < 0 || pipe(pfd) < 0){ dup2(fd, 1); dup2(fd, 2); close(fd); return; }
    pid_t pid = fork();
    if (pid == 0){                                    // potomek = tee: pipe -> konzole + log
        signal(SIGPIPE, SIG_IGN);
        close(pfd[1]);
        char buf[512]; int n;
        while ((n = read(pfd[0], buf, sizeof(buf))) > 0){ write(con, buf, n); write(fd, buf, n); fsync(fd); }
        _exit(0);
    }
    close(pfd[0]); close(fd); close(con);
    if (pid < 0) return;
    dup2(pfd[1], 1); dup2(pfd[1], 2); close(pfd[1]);
    setvbuf(stdout, NULL, _IOLBF, 0);
#endif
}

void _init(void){
    log_open();
    crash_arm();
    printf("\n===== PAX PC 386 (tiny386) %s =====\n", PC_VERSION); FL();

    int fb_fd = open(FB_PATH, O_RDWR);
    if (fb_fd < 0){ perror("[FB] open"); return; }
    size_t fbsz = (size_t)SCREEN_WIDTH * SCREEN_HEIGHT * 2;
    g_fb = (color_t *)mmap(0, fbsz, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (g_fb == MAP_FAILED){ perror("[FB] mmap"); close(fb_fd); return; }

    cfg_load();
    font4_init();
    input_open();
    otg_scan();
    sd_mount();
    check_free_space();
#ifdef PC_HOSTTEST
    if (getenv("PC_PRNTEST")){                    // test tiskarny: soubor -> LPT1 -> tisk
        FILE *f = fopen(getenv("PC_PRNTEST"), "rb");
        int c;
        while (f && (c = fgetc(f)) != EOF) lpt_putc(c);
        if (f) fclose(f);
        g_cfg.prn = getenv("PC_PRNMODE") ? atoi(getenv("PC_PRNMODE")) : PRN_AUTO;
        lpt_flush();
        return;
    }
#ifdef PC_HOSTTEST_ROT
    g_cfg.rot = PC_HOSTTEST_ROT;
#endif
#ifdef PC_HOSTTEST_VIEW
    g_cfg.view = PC_HOSTTEST_VIEW;
#endif
#ifdef PC_HOSTTEST_SND
    g_cfg.sound = PC_HOSTTEST_SND;
#endif
#ifdef PC_HOSTTEST_REALTIME
    g_cfg.realtime = PC_HOSTTEST_REALTIME;
#endif
#ifdef PC_HOSTTEST_A
    snprintf(g_cfg.imgA, PATHLEN, "%s", PC_HOSTTEST_A);
#endif
    run_pc();
#else
    if (main_menu()) run_pc();         // pc_new neumi uklid -> po emulaci konec slotu
#endif

    for (int i = 0; i < g_notg; i++) close(g_ofd[i]);
    if (g_kfd >= 0) close(g_kfd);
    if (g_tfd >= 0) close(g_tfd);
    munmap(g_fb, fbsz);
    close(fb_fd);
    printf("========================================\n"); FL();
}

int main(void){ _init(); return 0; }
