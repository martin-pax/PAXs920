// gba.c — PAX S920 frontend pro Game Boy / Color / Advance, mini libretro frontend.
// Tri libretro jadra v jednom .so: gpSP (GBA), pro GB/GBC gnuboy (gnub_retro_*, rychly, vychozi)
// nebo Gambatte (gb_retro_*, presnejsi, pomalejsi) - volba v menu.
// Menu: vyber hry (prohlizec slozek), otoceni obrazu, zvuk + hlasitost.
//
// Model stejny jako AI/genesis.c:
//   _init() = vstupni bod (vola Loader), /dev/fb 320x240 RGB565, /dev/keypad vstup.
// gpSP je libretro jadro: my jsme "frontend" - dodame callbacky (video/input/env)
// a volame retro_init / retro_load_game / retro_run.
//
// GBA obraz 240x160 -> 1:1 doprostred 320x240, cely displej otoceny o 180°
// (PAX se drzi naleato, stejne jako u Genesis).

#define _GNU_SOURCE        // dl_iterate_phdr
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include <stdbool.h>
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
#include <link.h>           // dl_iterate_phdr (C++ konstruktory)

#include "libretro.h"
#include "font8x8_basic.h"     // 8x8 ASCII font (z AI/)

// Gambatte (GB/GBC) - libretro API prejmenovane na gb_retro_* (viz Makefile)
void gb_retro_set_environment(retro_environment_t);
void gb_retro_set_video_refresh(retro_video_refresh_t);
void gb_retro_set_audio_sample(retro_audio_sample_t);
void gb_retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void gb_retro_set_input_poll(retro_input_poll_t);
void gb_retro_set_input_state(retro_input_state_t);
void gb_retro_init(void);
void gb_retro_deinit(void);
bool gb_retro_load_game(const struct retro_game_info *);
void gb_retro_unload_game(void);
void gb_retro_run(void);
void gb_retro_get_system_av_info(struct retro_system_av_info *);
// gnuboy (GB/GBC) - nas adapter gnuboy_pax.c, symboly gnub_retro_* (viz Makefile)
void gnub_retro_set_environment(retro_environment_t);
void gnub_retro_set_video_refresh(retro_video_refresh_t);
void gnub_retro_set_audio_sample(retro_audio_sample_t);
void gnub_retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void gnub_retro_set_input_poll(retro_input_poll_t);
void gnub_retro_set_input_state(retro_input_state_t);
void gnub_retro_init(void);
void gnub_retro_deinit(void);
bool gnub_retro_load_game(const struct retro_game_info *);
void gnub_retro_unload_game(void);
void gnub_retro_run(void);
void gnub_retro_get_system_av_info(struct retro_system_av_info *);

typedef uint16_t color_t;      // RGB565 pixel

#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#define BPP           2
#define FB_PATH       "/dev/fb"
#define KEYPAD_PATH   "/dev/keypad"
#define SYS_DIR       "/data/app/MAINAPP"          // sem by sel gba_bios.bin (jinak vestaveny)
#define NODRC_FLAG    "/data/app/MAINAPP/gba_nodrc" // existuje -> interpret misto dynarecu

#define GBA_W 240
#define GBA_H 160

// ---- scankody PAX klavesnice ----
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
#define SC_ESC   223   // X / cervene zruseni -> konec

#define GBA_VERSION "v0.16-pauza"

static inline void FL(void){ fflush(stdout); }

// ---- watchdog: po timeoutu vypise program counter (kde to visi) a skonci ----
static void watchdog_handler(int sig, siginfo_t *si, void *uc){
    (void)sig; (void)si;
    ucontext_t *u = (ucontext_t*)uc;
    unsigned long pc = (unsigned long)u->uc_mcontext.arm_pc;
    unsigned long lr = (unsigned long)u->uc_mcontext.arm_lr;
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
        static char mb[16384]; int r;   // velky blok: stary kernel pri malych read() radky vynechaval
        while ((r = read(mf, mb, sizeof(mb))) > 0) write(1, mb, r);
        close(mf);
    }
    _exit(42);
}
static void watchdog_arm(int secs){
    struct sigaction sa; memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = watchdog_handler;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGALRM, &sa, NULL);
    sigaction(SIGSEGV, &sa, NULL);   // pad -> taky vypsat pc
    sigaction(SIGILL,  &sa, NULL);   // spatna instrukce z dynarecu
    sigaction(SIGBUS,  &sa, NULL);
    alarm(secs);
}

// ================= keypad (/dev/keypad, input_event) =================
static int kbd_open(void){
    int fd = open(KEYPAD_PATH, O_RDWR | O_NONBLOCK);
    if (fd < 0){ perror("[KBD] open"); return -1; }
    return fd;
}

// ---- konfigurace (textovy soubor CFG_PATH), po radcich:
//      otoceni 0..3 / posledni slozka / zvuk 0|1 / hlasitost 0..200 % ----
// Otoceni g_rot * 90°: 2 = naleato jako Genesis (vychozi), 1/3 = nastojato
// (GBA 240 = presne sirka displeje), 0 = naleato obracene.
#define CFG_PATH  "/data/app/MAINAPP/gba.cfg"
#define GAMES_DIR "/data/app/MAINAPP/lib/roms" // vychozi slozka s hrami
#define SD_DIR    "/mnt/sdcard"                // SD karta (pripojuje sd_mount, jako Basilisk loader)
#define ROMS_DIR  SD_DIR "/ROMS"                   // hry na karte - zastupce v GAMES_DIR
#define OLD_GAMES_DIR "/data/app/MAINAPP/gba"   // v0.02/0.03 - presmerovat na GAMES_DIR
static int  g_rot = 2;
static char g_dir[256] = GAMES_DIR;
static int  g_sound = 1;
static int  g_volume = 100;
static int  g_gbcore = 0;   // GB/GBC jadro: 0 = gnuboy, 1 = Gambatte
static void cfg_load(void){
    FILE *f = fopen(CFG_PATH, "r");
    if (!f) return;
    char line[256];
    if (fgets(line, sizeof(line), f) && line[0] >= '0' && line[0] <= '3') g_rot = line[0] - '0';
    if (fgets(line, sizeof(line), f)){
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '/' && strcmp(line, OLD_GAMES_DIR)) strcpy(g_dir, line);
    }
    if (fgets(line, sizeof(line), f)) g_sound = atoi(line) ? 1 : 0;
    if (fgets(line, sizeof(line), f)){
        int v = atoi(line);
        if (v >= 0 && v <= 200) g_volume = v;
    }
    if (fgets(line, sizeof(line), f)) g_gbcore = atoi(line) ? 1 : 0;
    fclose(f);
}
static void cfg_save(void){
    FILE *f = fopen(CFG_PATH, "w");
    if (!f){ perror("[CFG] save"); return; }
    fprintf(f, "%d\n%s\n%d\n%d\n%d\n", g_rot, g_dir, g_sound, g_volume, g_gbcore);
    fclose(f);
}

// scankod -> bit libretro joypadu. Smerove klavesy se toci s obrazem:
//   rot 2 (naleato, Genesis): 6 nahoru, 4 dolu, 2 vlevo, 8 vpravo, 1=A, 7=B, 3=L, 9=R
//   rot 1/3 (nastojato):      2 nahoru, 8 dolu, 4 vlevo, 6 vpravo, 3=A, 1=B, 7=L, 9=R
//   rot 0 (naleato obracene): 4 nahoru, 6 dolu, 8 vlevo, 2 vpravo
// Vzdy: Zel=START, F=SELECT.
static int scancode_to_bit(int code){
    static const int dirs[4][4] = {   // [rot] = scankod pro UP, DOWN, LEFT, RIGHT
        { SC_4, SC_6, SC_8, SC_2 },
        { SC_2, SC_8, SC_4, SC_6 },
        { SC_6, SC_4, SC_2, SC_8 },
        { SC_2, SC_8, SC_4, SC_6 },
    };
    const int *d = dirs[g_rot];
    if (code == d[0]) return RETRO_DEVICE_ID_JOYPAD_UP;
    if (code == d[1]) return RETRO_DEVICE_ID_JOYPAD_DOWN;
    if (code == d[2]) return RETRO_DEVICE_ID_JOYPAD_LEFT;
    if (code == d[3]) return RETRO_DEVICE_ID_JOYPAD_RIGHT;
    int portrait = g_rot & 1;
    switch (code){
        case SC_1:     return portrait ? RETRO_DEVICE_ID_JOYPAD_B : RETRO_DEVICE_ID_JOYPAD_A;
        case SC_3:     return portrait ? RETRO_DEVICE_ID_JOYPAD_A : RETRO_DEVICE_ID_JOYPAD_L;
        case SC_7:     return portrait ? RETRO_DEVICE_ID_JOYPAD_L : RETRO_DEVICE_ID_JOYPAD_B;
        case SC_9:     return RETRO_DEVICE_ID_JOYPAD_R;
        case SC_ENTER: return RETRO_DEVICE_ID_JOYPAD_START;
        case SC_FUNC:  return RETRO_DEVICE_ID_JOYPAD_SELECT;
    }
    return -1;
}

// Drzeni od val=1 do val=0 + min. podrzeni HOLD_FRAMES (kratke tuknuti se neztrati).
#define HOLD_FRAMES 8
static int g_hold[16];
static int g_down[16];
static int kbd_pump(int fd){
    if (fd < 0) return 0;
    struct input_event ev;
    while (read(fd, &ev, sizeof(ev)) == (int)sizeof(ev)){
        if (ev.type != EV_KEY || ev.value < 0 || ev.value > 2) continue;
        if (ev.code == SC_ESC){ if (ev.value == 1) return 1; continue; }
        int bit = scancode_to_bit(ev.code);
        if (bit < 0) continue;
        if (ev.value == 0) g_down[bit] = 0;
        else { g_down[bit] = 1; g_hold[bit] = HOLD_FRAMES; }
    }
    return 0;
}
static int16_t g_pad;   // aktualni maska pro tento snimek
static void pad_update(void){
    int16_t pad = 0;
    for (int b = 0; b < 16; b++){
        if (g_down[b] || g_hold[b] > 0) pad |= (1 << b);
        if (g_hold[b] > 0) g_hold[b]--;
    }
    g_pad = pad;
}

// ================= libretro callbacky =================
static color_t *g_fb;
static double g_core_rate = 32768;     // vzorkovaci frekvence zvuku jadra (stereo)
static unsigned long g_frames = 0;

static void core_log(enum retro_log_level level, const char *fmt, ...){
    (void)level;
    va_list ap; va_start(ap, fmt);
    printf("[CORE] "); vprintf(fmt, ap);
    va_end(ap); FL();
}

static bool env_cb(unsigned cmd, void *data){
    switch (cmd){
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
            ((struct retro_log_callback*)data)->log = core_log;
            return true;
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
            return *(enum retro_pixel_format*)data == RETRO_PIXEL_FORMAT_RGB565;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
            *(const char**)data = SYS_DIR;
            return true;
        case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
            return true;
        case RETRO_ENVIRONMENT_GET_CAN_DUPE:    // Gambatte bez toho hru nenacte; video_cb(NULL) umime
            *(bool*)data = true;
            return true;
        case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
            g_core_rate = ((struct retro_system_av_info*)data)->timing.sample_rate;
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            struct retro_variable *v = data;
            if (v->key && !strcmp(v->key, "gpsp_drc")){
                v->value = (access(NODRC_FLAG, F_OK) == 0) ? "disabled" : "enabled";
                return true;
            }
            if (v->key && !strcmp(v->key, "gpsp_sound_rate")){
                v->value = "32768";     // polovina prace oproti 65536, PAX hraje 32000
                return true;
            }
            v->value = NULL;            // ostatni volby = vychozi hodnoty jadra
            return false;
        }
    }
    return false;
}

// Rozmer "virtualni" obrazovky pri aktualnim otoceni (nastojato 240x320).
#define VW ((g_rot & 1) ? SCREEN_HEIGHT : SCREEN_WIDTH)
#define VH ((g_rot & 1) ? SCREEN_WIDTH : SCREEN_HEIGHT)

// Obraz w x h RGB565 -> stred displeje, otoceno o g_rot*90° (zapis primo do fb).
// Pro kazde otoceni: pocatek radku zdroje ve fb (d) a krok fb pri x+1 (dx).
static void blit_rot(const void *data, unsigned w, unsigned h, size_t pitch){
    const int W = SCREEN_WIDTH, H = SCREEN_HEIGHT;
    int portrait = g_rot & 1;
    int vw = portrait ? H : W, vh = portrait ? W : H;   // rozmer "virtualni" obrazovky
    if ((int)w > vw) w = vw;
    if ((int)h > vh) h = vh;
    int xoff = (vw - (int)w) / 2, yoff = (vh - (int)h) / 2;
    const uint8_t *src = data;
    for (unsigned y = 0; y < h; y++){
        const color_t *s = (const color_t*)(src + y * pitch);
        int vx = xoff, vy = yoff + y;   // virtualni souradnice prvniho pixelu radku
        color_t *d; int dx;
        switch (g_rot){
            case 0:  d = g_fb + vy * W + vx;                       dx = 1;  break;
            case 1:  d = g_fb + vx * W + (W - 1 - vy);             dx = W;  break;
            case 2:  d = g_fb + (H - 1 - vy) * W + (W - 1 - vx);   dx = -1; break;
            default: d = g_fb + (H - 1 - vx) * W + vy;             dx = -W; break;
        }
        for (unsigned x = 0; x < w; x++, d += dx) *d = s[x];
    }
}

// GB/GBC 160x144 je maly -> zvetsit 1.5x na 240x216 (nearest), vejde se v obou orientacich
#define GBS_W 240
#define GBS_H 216
static color_t g_gbscr[GBS_W * GBS_H];
static void scale_gb(const void *data, size_t pitch){
    static int xs[GBS_W], ys[GBS_H], init = 0;
    if (!init){
        for (int x = 0; x < GBS_W; x++) xs[x] = x * 2 / 3;
        for (int y = 0; y < GBS_H; y++) ys[y] = y * 2 / 3;
        init = 1;
    }
    for (int y = 0; y < GBS_H; y++){
        const color_t *s = (const color_t*)((const uint8_t*)data + ys[y] * pitch);
        color_t *d = g_gbscr + y * GBS_W;
        for (int x = 0; x < GBS_W; x++) d[x] = s[xs[x]];
    }
    blit_rot(g_gbscr, GBS_W, GBS_H, GBS_W * BPP);
}

static void video_cb(const void *data, unsigned w, unsigned h, size_t pitch){
    g_frames++;
    if (!data) return;                        // NULL = preskoceny snimek
    if (w == 160 && h == 144) scale_gb(data, pitch);
    else blit_rot(data, w, h, pitch);
}

// ================= zvuk: /dev/snd/dsp (OSS), jako Genesis =================
// PAX: S16_LE, mono, 32000 Hz, blokujici zapis (zaroven paci emulaci).
// Jadro dava stereo na g_core_rate -> prevzorkujeme (nearest) na mono g_dsp_rate.
#define DSP_PATH "/dev/snd/dsp"
#define SND_RATE 32000
static int g_dsp_fd = -1;
static int g_dsp_rate = SND_RATE;
static double g_res_pos = 0;          // pozice ve vstupu (zlomek z minuleho bloku)

static void audio_open(void){
    int fd = open(DSP_PATH, O_WRONLY);
    if (fd < 0) fd = open("/dev/dsp", O_WRONLY);
    if (fd < 0){ perror("[SND] open dsp"); return; }
    int fmt = AFMT_S16_LE, ch = 1, rate = SND_RATE;
    ioctl(fd, SOUND_PCM_WRITE_BITS,     &fmt);
    ioctl(fd, SOUND_PCM_WRITE_CHANNELS, &ch);
    ioctl(fd, SOUND_PCM_WRITE_RATE,     &rate);
    if (rate < 8000 || rate > 96000) rate = SND_RATE;
    printf("[SND] dsp fmt=0x%x ch=%d rate=%d, jadro %.0f Hz\n", fmt, ch, rate, g_core_rate); FL();
    g_dsp_fd = fd; g_dsp_rate = rate; g_res_pos = 0;
}
static void audio_close(void){
    if (g_dsp_fd >= 0){ close(g_dsp_fd); g_dsp_fd = -1; }
}
// DSP obcas prestane brat data (write vraci 0/EAGAIN porad dokola) -> driv to viselo navzdy.
// Ted: stoji-li > 300 ms, zbytek zahodime a DSP znovu otevreme; podruhe zvuk vypneme
// (g_dsp_fd = -1 -> tempo drzi casovac ve smycce hry).
#define DSP_STALL_US 300000
static int g_dsp_stalls = 0;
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
        struct timeval tv; gettimeofday(&tv, NULL);
        long t = tv.tv_sec * 1000000L + tv.tv_usec;
        if (!t0) t0 = t;
        else if (t - t0 > DSP_STALL_US){
            printf("[SND] DSP stoji (write=%d errno=%d, zbyva %d B), zasek c. %d\n", n, n < 0 ? e : 0, len, ++g_dsp_stalls); FL();
            audio_close();
            if (g_dsp_stalls < 2) audio_open();
            else { printf("[SND] zvuk vypnut\n"); FL(); }
            return;
        }
        usleep(500);
    }
}
static size_t audio_batch_cb(const int16_t *data, size_t frames){
    if (g_dsp_fd < 0 || !frames) return frames;
    // PAX DSP bere jen nasobky 4 B (2 vzorky) - na zbytek 2 B vraci write()=0 navzdy.
    // Proto zapisujeme jen sude pocty vzorku, lichy posledni ceka v out[0] na dalsi blok.
    static int16_t out[4096];
    static int n = 0;
    double step = g_core_rate / g_dsp_rate;
    for (; g_res_pos < frames; g_res_pos += step){
        const int16_t *f = data + 2 * (size_t)g_res_pos;
        int v = ((f[0] + f[1]) / 2) * g_volume / 100;
        out[n++] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        if (n == (int)(sizeof(out) / sizeof(out[0]))){ write_all(out, n * 2); n = 0; }
    }
    g_res_pos -= frames;
    if (n >= 2){
        int even = n & ~1;
        write_all(out, even * 2);
        if (n & 1) out[0] = out[n - 1];
        n &= 1;
    }
    return frames;
}
static void audio_cb(int16_t l, int16_t r){
    int16_t f[2] = { l, r };
    audio_batch_cb(f, 1);
}
static void   input_poll_cb(void){}
static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id){
    if (port || device != RETRO_DEVICE_JOYPAD || index) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return g_pad;
    return (g_pad >> id) & 1;
}


static long now_us(void){
    struct timeval t; gettimeofday(&t, NULL);
    return t.tv_sec * 1000000L + t.tv_usec;
}

// zahodi cekajici udalosti a vynuluje tlacitka; ceka, az keypad 150 ms mlci (max 1 s)
static void kbd_flush(int fd){
    for (int b = 0; b < 16; b++) g_hold[b] = g_down[b] = 0;
    g_pad = 0;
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

// ================= MENU (kresli se do platna VW x VH, pak blit_rot) =================
static color_t g_canvas[SCREEN_WIDTH * SCREEN_HEIGHT];

static inline color_t rgb565(int r, int g, int b){
    return (color_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
#define COL_SEL  rgb565(255,255,0)
#define COL_TXT  rgb565(230,230,230)
#define COL_DIR  rgb565(120,200,255)
#define COL_HELP rgb565(170,170,170)
#define COL_TIT  rgb565(40,40,120)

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
// text oriznuty na max znaku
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
static void canvas_present(void){ blit_rot(g_canvas, VW, VH, VW * BPP); }

// nove stisknute bity padu (hrana); -1 = cerveny X
static int menu_input(int kfd, int16_t *prev){
    if (kbd_pump(kfd)) return -1;
    pad_update();
    int pressed = g_pad & ~*prev;
    *prev = g_pad;
    return pressed;
}
#define B(id)   (1 << RETRO_DEVICE_ID_JOYPAD_##id)
#define M_OK    (B(A) | B(START))
#define M_BACK  B(B)

// ---- prohlizec souboru: slozky + .gba/.agb/.bin, ".." nahoru ----
#define MAX_ENT 512
// ================= SD karta =================
// Jako Basilisk loader: OsMount z /usr/lib/libosal.so (mount(2) primo nesmime).
// dlopen/dlsym NEimportujeme: toolchain je da jen jako GLIBC_2.34 a s .symver @GLIBC_2.4
// Loader gba.so vubec nenacetl (segfault). Adresy najdeme za behu v uz nactene libdl.so.2
// (dl_iterate_phdr + DT_HASH/DT_SYMTAB/DT_STRTAB).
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
    if (hash < base) hash += base;              // jako u konstruktoru: posunute / neposunute
    if (symtab < base) symtab += base;
    if (strtab < base) strtab += base;
    unsigned nsym = ((const uint32_t*)hash)[1];  // nchain = pocet symbolu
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
        if (!p_dlopen || !p_dlsym){ printf("[SD] libdl nenalezena (dlopen %p dlsym %p)\n", p_dlopen, p_dlsym); FL(); return; }
        void *h = p_dlopen("/usr/lib/libosal.so", RTLD_LAZY);
        int (*os_mount)(const char*, const char*, const char*, unsigned long, const void*) =
            h ? (int (*)(const char*, const char*, const char*, unsigned long, const void*))p_dlsym(h, "OsMount") : NULL;
        if (!os_mount){ printf("[SD] OsMount nenalezen (h=%p)\n", h); FL(); return; }
        // karta s oddilem -> mmcblk0p1; naformatovana "cela" (Windows, bez MBR) -> mmcblk0
        const char *dev = access("/dev/block/mmcblk0p1", F_OK) == 0 ? "/dev/block/mmcblk0p1" : "/dev/block/mmcblk0";
        int r = os_mount(dev, SD_DIR, "vfat", 0, NULL);
        printf("[SD] OsMount %s -> %d\n", dev, r); FL();
    }
    if (!sd_mounted()){ printf("[SD] karta nepripojena\n"); FL(); return; }
    mkdir(ROMS_DIR, 0777);
    printf("[SD] karta v %s, hry v %s\n", SD_DIR, ROMS_DIR); FL();
}

static struct ent { char name[128]; char isdir; } g_ent[MAX_ENT];
static int g_nent;

static int ent_cmp(const void *a, const void *b){
    const struct ent *x = a, *y = b;
    if (x->isdir != y->isdir) return y->isdir - x->isdir;   // slozky prvni
    return strcasecmp(x->name, y->name);
}
static int is_rom(const char *n){
    const char *e = strrchr(n, '.');
    return e && (!strcasecmp(e, ".gba") || !strcasecmp(e, ".agb") || !strcasecmp(e, ".bin") ||
                 !strcasecmp(e, ".gb")  || !strcasecmp(e, ".gbc"));
}
static int is_gb_rom(const char *n){
    const char *e = strrchr(n, '.');
    return e && (!strcasecmp(e, ".gb") || !strcasecmp(e, ".gbc"));
}
static int scan_dir(const char *dir){
    g_nent = 0;
    DIR *d = opendir(dir);
    if (!d) return -1;
    if (strcmp(dir, "/")){ strcpy(g_ent[0].name, ".."); g_ent[0].isdir = 1; g_nent = 1; }
    struct dirent *de;
    while ((de = readdir(d)) && g_nent < MAX_ENT){
        if (de->d_name[0] == '.') continue;          // skryte, . a ..
        if (strlen(de->d_name) >= sizeof(g_ent[0].name)) continue;
        char path[512]; struct stat st;
        snprintf(path, sizeof(path), "%s/%s", strcmp(dir, "/") ? dir : "", de->d_name);
        if (stat(path, &st) != 0) continue;
        int isdir = S_ISDIR(st.st_mode);
        if (!isdir && !is_rom(de->d_name)) continue;
        strcpy(g_ent[g_nent].name, de->d_name);
        g_ent[g_nent].isdir = isdir;
        g_nent++;
    }
    closedir(d);
    int skip = (g_nent && !strcmp(g_ent[0].name, "..")) ? 1 : 0;
    qsort(g_ent + skip, g_nent - skip, sizeof(g_ent[0]), ent_cmp);
    // v lib/roms hned pod ".." zastupce na kartu (jmeno zacinajici '/' = absolutni cesta)
    if (!strcmp(dir, GAMES_DIR) && g_nent < MAX_ENT && access(ROMS_DIR, F_OK) == 0){
        memmove(g_ent + skip + 1, g_ent + skip, (g_nent - skip) * sizeof(g_ent[0]));
        strcpy(g_ent[skip].name, ROMS_DIR); g_ent[skip].isdir = 1;
        g_nent++;
    }
    // na karte (v jakekoli slozce) zastupce zpet do lib/roms v pameti PAX
    else if (!strncmp(dir, SD_DIR, strlen(SD_DIR)) && g_nent < MAX_ENT){
        memmove(g_ent + skip + 1, g_ent + skip, (g_nent - skip) * sizeof(g_ent[0]));
        strcpy(g_ent[skip].name, GAMES_DIR); g_ent[skip].isdir = 1;
        g_nent++;
    }
    return 0;
}
// g_dir o uroven vys (vraci jmeno opustene slozky do 'from', aby na ni zustal kurzor)
static void dir_up(char *from, size_t fsz){
    char *sl = strrchr(g_dir, '/');
    if (!sl) return;
    snprintf(from, fsz, "%s", sl + 1);
    if (sl == g_dir) g_dir[1] = 0; else *sl = 0;
}

// Vybere hru. Vraci 1 a plnou cestu v 'out', nebo 0 = zpet do menu.
static int browse(int kfd, char *out, size_t osz){
    char from[128] = "";
    if (scan_dir(g_dir) < 0){ strcpy(g_dir, GAMES_DIR); if (scan_dir(g_dir) < 0){ strcpy(g_dir, "/"); scan_dir(g_dir); } }
    int cur = 0, top = 0;
    int16_t prev = 0;
    kbd_flush(kfd);
    for (;;){
        int rows = (VH - 26) / 10;
        int p = menu_input(kfd, &prev);
        if (p < 0) return 0;
        if (g_nent){
            if (p & B(UP))    cur = (cur + g_nent - 1) % g_nent;
            if (p & B(DOWN))  cur = (cur + 1) % g_nent;
            if (p & B(LEFT))  { cur -= rows; if (cur < 0) cur = 0; }
            if (p & B(RIGHT)) { cur += rows; if (cur >= g_nent) cur = g_nent - 1; }
        }
        int go_up = (p & M_BACK) || ((p & M_OK) && g_nent && !strcmp(g_ent[cur].name, ".."));
        if (go_up && strcmp(g_dir, "/")){
            dir_up(from, sizeof(from));
            scan_dir(g_dir);
            cur = 0;
            for (int i = 0; i < g_nent; i++) if (!strcmp(g_ent[i].name, from)){ cur = i; break; }
            top = 0;
        } else if ((p & M_OK) && g_nent){
            char path[512];
            if (g_ent[cur].name[0] == '/') snprintf(path, sizeof(path), "%s", g_ent[cur].name);
            else snprintf(path, sizeof(path), "%s/%s", strcmp(g_dir, "/") ? g_dir : "", g_ent[cur].name);
            if (g_ent[cur].isdir){
                if (strlen(path) < sizeof(g_dir) && scan_dir(path) == 0){ strcpy(g_dir, path); cur = top = 0; }
                else scan_dir(g_dir);
            } else {
                snprintf(out, osz, "%s", path);
                cfg_save();                          // zapamatuj slozku
                return 1;
            }
        }

        if (cur < top) top = cur;
        if (cur >= top + rows) top = cur - rows + 1;
        canvas_begin(g_dir);
        int cols = VW / 8 - 2;
        for (int i = 0; i < rows && top + i < g_nent; i++){
            const struct ent *e = &g_ent[top + i];
            int y = 16 + i * 10, sel = (top + i == cur);
            char line[140];
            if (e->name[0] == '/') snprintf(line, sizeof(line), strncmp(e->name, SD_DIR, strlen(SD_DIR)) ? "[PAXfs]" : "[SD karta]");
            else snprintf(line, sizeof(line), e->isdir ? "[%s]" : "%s", e->name);
            if (sel) fill_rect(0, y - 1, VW, 10, rgb565(60,60,60));
            draw_text(8, y, line, sel ? COL_SEL : e->isdir ? COL_DIR : COL_TXT, cols);
        }
        if (!g_nent) draw_text(8, 20, "(prazdne)", COL_HELP, 30);
        draw_text(2, VH - 9, "A/Zel=otevrit B=zpet X=menu", COL_HELP, VW / 8);
        canvas_present();
        usleep(20000);
    }
}

static const char *ROT_NAME[4] = { "na sirku obracene", "na vysku", "na sirku", "na vysku obracene" };
static const int   ROT_NEXT[4] = { 2, 3, 1, 0 };   // cyklus: sirka -> vyska -> vyska obr. -> sirka obr.

// Hlavni menu. Vraci 1 = spustit hru (cesta v 'out'), 0 = konec.
static int main_menu(int kfd, char *out, size_t osz){
    enum { R_PLAY, R_ROT, R_SOUND, R_VOL, R_GBCORE, R_QUIT, NROWS };
    static int cur = 0;
    int16_t prev = 0;
    int dirty = 0;                                  // zmena zvuku -> ulozit
    kbd_flush(kfd);
    for (;;){
        int p = menu_input(kfd, &prev);
        if (p < 0){ if (dirty) cfg_save(); return 0; }
        if (p & B(UP))   cur = (cur + NROWS - 1) % NROWS;
        if (p & B(DOWN)) cur = (cur + 1) % NROWS;
        int lr = (p & B(LEFT)) ? -1 : (p & B(RIGHT)) ? 1 : 0;
        if (cur == R_ROT && ((p & M_OK) || lr)){
            // otoceni zmeni i smerove klavesy -> vycistit vstup
            g_rot = ROT_NEXT[g_rot];
            cfg_save();
            memset(g_fb, 0, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
            kbd_flush(kfd); prev = 0;
        } else if (cur == R_SOUND && ((p & M_OK) || lr)){
            g_sound = !g_sound; dirty = 1;
        } else if (cur == R_VOL && lr){
            g_volume += lr * 10;
            if (g_volume < 0)   g_volume = 0;
            if (g_volume > 200) g_volume = 200;
            dirty = 1;
        } else if (cur == R_GBCORE && ((p & M_OK) || lr)){
            g_gbcore = !g_gbcore; dirty = 1;
        } else if (p & M_OK){
            if (dirty){ cfg_save(); dirty = 0; }
            if (cur == R_QUIT) return 0;
            if (cur == R_PLAY){
                if (browse(kfd, out, osz)) return 1;
                memset(g_fb, 0, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
                kbd_flush(kfd); prev = 0;
            }
        }

        canvas_begin("GAME BOY GB/GBC/GBA " GBA_VERSION);
        char rot[48], snd[24], vol[32], gbc[40];
        snprintf(rot, sizeof(rot), "Obraz: < %s >", ROT_NAME[g_rot]);
        snprintf(snd, sizeof(snd), "Zvuk: < %s >", g_sound ? "ZAP" : "VYP");
        snprintf(vol, sizeof(vol), "Hlasitost: < %d%% >", g_volume);
        snprintf(gbc, sizeof(gbc), "GB jadro: < %s >", g_gbcore ? "Gambatte" : "gnuboy");
        const char *rows[NROWS] = { "Vybrat hru", rot, snd, vol, gbc, "Konec" };
        for (int i = 0; i < NROWS; i++){
            int y = 26 + i * 16;
            if (i == cur){ fill_rect(0, y - 3, VW, 14, rgb565(60,60,60)); draw_text(4, y, ">", COL_SEL, 1); }
            draw_text(16, y, rows[i], i == cur ? COL_SEL : COL_TXT, VW / 8 - 2);
        }
        int y = VH - 60;
        draw_text(2, y,      g_rot & 1 ? "Sipky 2/8/4/6" : g_rot == 2 ? "Sipky 6/4/2/8" : "Sipky 4/6/8/2", COL_HELP, 30);
        draw_text(2, y + 10, g_rot & 1 ? "A=3 B=1 L=7 R=9" : "A=1 B=7 L=3 R=9", COL_HELP, 30);
        draw_text(2, y + 20, "START=Zel SELECT=F", COL_HELP, 30);
        draw_text(2, y + 30, "Ve hre: X = pauza", COL_HELP, 30);
        draw_text(2, y + 40, "V menu: X = konec", COL_HELP, 30);
        canvas_present();
        usleep(20000);
    }
}

// Pauza ve hre (cerveny X). Vraci 1 = pokracovat ve hre, 0 = ukoncit hru (zpet do hlavniho menu).
static int pause_menu(int kfd){
    enum { P_CONT, P_SOUND, P_VOL, P_QUIT, NP };
    int cur = 0, dirty = 0;
    int16_t prev = 0;
    kbd_flush(kfd);
    pad_update(); prev = g_pad;                     // drzene klavesy ze hry neber jako stisk
    for (;;){
        int p = menu_input(kfd, &prev);
        if (p < 0){ if (dirty) cfg_save(); return 1; }          // X znovu = zpet do hry
        if (p & B(UP))   cur = (cur + NP - 1) % NP;
        if (p & B(DOWN)) cur = (cur + 1) % NP;
        int lr = (p & B(LEFT)) ? -1 : (p & B(RIGHT)) ? 1 : 0;
        if (cur == P_SOUND && ((p & M_OK) || lr)){ g_sound = !g_sound; dirty = 1; }
        else if (cur == P_VOL && lr){
            g_volume += lr * 10;
            if (g_volume < 0)   g_volume = 0;
            if (g_volume > 200) g_volume = 200;
            dirty = 1;
        } else if (p & M_OK){
            if (dirty) cfg_save();
            if (cur == P_CONT) return 1;
            if (cur == P_QUIT) return 0;
        }
        if (p & M_BACK){ if (dirty) cfg_save(); return 1; }
        canvas_begin("PAUZA");
        char snd[24], vol[32];
        snprintf(snd, sizeof(snd), "Zvuk: < %s >", g_sound ? "ZAP" : "VYP");
        snprintf(vol, sizeof(vol), "Hlasitost: < %d%% >", g_volume);
        const char *rows[NP] = { "Pokracovat", snd, vol, "Ukoncit hru" };
        for (int i = 0; i < NP; i++){
            int y = 26 + i * 16;
            if (i == cur){ fill_rect(0, y - 3, VW, 14, rgb565(60,60,60)); draw_text(4, y, ">", COL_SEL, 1); }
            draw_text(16, y, rows[i], i == cur ? COL_SEL : COL_TXT, VW / 8 - 2);
        }
        draw_text(2, VH - 19, "A/Zel=vybrat  B/X=zpet do hry", COL_HELP, VW / 8);
        draw_text(2, VH - 9,  "Ukoncit hru = ulozi pozici", COL_HELP, VW / 8);
        canvas_present();
        usleep(20000);
    }
}

// ================= SPUSTENI HRY =================
// Obe jadra maji stejne libretro API, lisi se jen jmeny funkci.
struct core {
    const char *name;
    int  need_data;                       // Gambatte chce ROM v pameti, gpSP si ji cte sam
    void (*set_environment)(retro_environment_t);
    void (*set_video_refresh)(retro_video_refresh_t);
    void (*set_audio_sample)(retro_audio_sample_t);
    void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*set_input_poll)(retro_input_poll_t);
    void (*set_input_state)(retro_input_state_t);
    void (*init)(void);
    void (*deinit)(void);
    bool (*load_game)(const struct retro_game_info *);
    void (*unload_game)(void);
    void (*run)(void);
    void (*get_av_info)(struct retro_system_av_info *);
};
static const struct core CORE_GBA = { "GBA", 0,
    retro_set_environment, retro_set_video_refresh, retro_set_audio_sample,
    retro_set_audio_sample_batch, retro_set_input_poll, retro_set_input_state,
    retro_init, retro_deinit, retro_load_game, retro_unload_game, retro_run,
    retro_get_system_av_info };
static const struct core CORE_GB = { "GB", 1,
    gb_retro_set_environment, gb_retro_set_video_refresh, gb_retro_set_audio_sample,
    gb_retro_set_audio_sample_batch, gb_retro_set_input_poll, gb_retro_set_input_state,
    gb_retro_init, gb_retro_deinit, gb_retro_load_game, gb_retro_unload_game, gb_retro_run,
    gb_retro_get_system_av_info };
static const struct core CORE_GNUB = { "GNUB", 0,     // gnuboy si ROM cte sam z cesty
    gnub_retro_set_environment, gnub_retro_set_video_refresh, gnub_retro_set_audio_sample,
    gnub_retro_set_audio_sample_batch, gnub_retro_set_input_poll, gnub_retro_set_input_state,
    gnub_retro_init, gnub_retro_deinit, gnub_retro_load_game, gnub_retro_unload_game, gnub_retro_run,
    gnub_retro_get_system_av_info };

// nacte cely soubor do malloc bufferu
static void *load_file(const char *path, size_t *size){
    FILE *f = fopen(path, "rb");
    if (!f){ perror("[ROM] open"); return NULL; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    void *buf = (sz > 0) ? malloc(sz) : NULL;
    if (buf && fread(buf, 1, sz, f) != (size_t)sz){ free(buf); buf = NULL; }
    fclose(f);
    *size = buf ? (size_t)sz : 0;
    return buf;
}

static void show_error(const char *msg){
    canvas_begin("CHYBA");
    draw_text(4, 30, msg, COL_SEL, VW / 8 - 1);
    canvas_present();
    sleep(2);
}

static void run_game(int kfd, const char *path){
    const struct core *c = !is_gb_rom(path) ? &CORE_GBA : g_gbcore ? &CORE_GB : &CORE_GNUB;
    memset(g_fb, 0, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
    canvas_begin("Nahravam...");
    draw_text(4, 30, strrchr(path, '/') ? strrchr(path, '/') + 1 : path, COL_TXT, VW / 8 - 1);
    canvas_present();

    c->set_environment(env_cb);
    c->set_video_refresh(video_cb);
    c->set_audio_sample(audio_cb);
    c->set_audio_sample_batch(audio_batch_cb);
    c->set_input_poll(input_poll_cb);
    c->set_input_state(input_state_cb);

    struct retro_game_info gi = { .path = path, .data = NULL, .size = 0, .meta = NULL };
    void *rom = NULL;
    if (c->need_data){
        size_t sz;
        rom = load_file(path, &sz);
        if (!rom){ show_error("Soubor nelze precist"); return; }
        gi.data = rom; gi.size = sz;
    }

    watchdog_arm(30);
    printf("[%s] init + load %s\n", c->name, path); FL();
    c->init();
    if (!c->load_game(&gi)){
        alarm(0);
        printf("[%s] CHYBA: hru nelze nacist\n", c->name); FL();
        c->deinit();
        free(rom);
        show_error("Hru nelze nacist");
        return;
    }
    alarm(0);
    struct retro_system_av_info av;
    memset(&av, 0, sizeof(av));
    c->get_av_info(&av);
    g_core_rate = av.timing.sample_rate > 0 ? av.timing.sample_rate : 32768;
    double fps = av.timing.fps > 1 ? av.timing.fps : 59.73;
    printf("[%s] bezim %ux%u %.2f fps, zvuk %.0f Hz (X = zpet)\n", c->name,
           av.geometry.base_width, av.geometry.base_height, fps, g_core_rate); FL();
    memset(g_fb, 0, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
    g_dsp_stalls = 0;
    if (g_sound) audio_open();
    kbd_flush(kfd);

    const long frame_us = (long)(1e6 / fps);
    long t_next = now_us(), t_stat = t_next;
    unsigned long f_stat = g_frames;
    for (;;){
        if (kbd_pump(kfd)){
            printf("[%s] X -> pauza\n", c->name); FL();
            audio_close();
            int cont = pause_menu(kfd);
            memset(g_fb, 0, SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
            if (!cont){ printf("[%s] ukoncit hru -> menu\n", c->name); FL(); break; }
            if (g_sound) audio_open();
            kbd_flush(kfd);
            t_next = now_us(); t_stat = t_next; f_stat = g_frames;
            continue;
        }
        pad_update();
        alarm(5);                       // zasekne-li se snimek > 5 s, watchdog vypise pc
        c->run();
        alarm(0);

        long t = now_us();
        if (t - t_stat >= 2000000){     // fps kazde 2 s
            audio_buf_info bi = { 0 };
            if (g_dsp_fd < 0 || ioctl(g_dsp_fd, SNDCTL_DSP_GETOSPACE, &bi) < 0) bi.bytes = -1;
            printf("[%s] fps=%.1f dsp volno=%d/%d B\n", c->name, (g_frames - f_stat) * 1e6 / (t - t_stat),
                   bi.bytes, bi.fragstotal * bi.fragsize); FL();
            t_stat = t; f_stat = g_frames;
        }
        // Tempo vzdy casovac: PAX DSP odebira data rychleji nez 32 kHz (hry bezely 67-90 fps),
        // jako hodiny se na nej spolehnout nejde. Blokujici zapis zustava jen jako brzda.
        t_next += frame_us;
        if (t_next > t) usleep(t_next - t);
        else if (t - t_next > 100000) t_next = t;   // nestihame -> nedohanet
    }

    audio_close();
    c->unload_game();                   // ulozi i pozici (SRAM) do SYS_DIR
    c->deinit();
    free(rom);
    kbd_flush(kfd);
}

// ================= C++ konstruktory (Gambatte) =================
// Loader vola nejdriv DT_INIT (= _init, cela aplikace) a az POTOM .init_array
// (staticke C++ objekty, napr. "static gambatte::GB gb"). Gambatte by tak bezel
// s nezkonstruovanymi objekty -> pad. Proto .init_array najdeme a zavolame sami
// a v tabulce je nahradime prazdnou funkci, aby je loader nevolal podruhe.
static void noop_ctor(void){}
static int run_ctors_cb(struct dl_phdr_info *info, size_t size, void *me){
    (void)size;
    uintptr_t base = info->dlpi_addr, addr = (uintptr_t)me;
    const ElfW(Phdr) *dyn = NULL;
    int mine = 0;
    for (int i = 0; i < info->dlpi_phnum; i++){
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type == PT_LOAD && addr >= base + ph->p_vaddr && addr < base + ph->p_vaddr + ph->p_memsz) mine = 1;
        if (ph->p_type == PT_DYNAMIC) dyn = ph;
    }
    if (!mine || !dyn) return 0;
    uintptr_t arr = 0; size_t sz = 0;
    for (const ElfW(Dyn) *d = (const ElfW(Dyn)*)(base + dyn->p_vaddr); d->d_tag != DT_NULL; d++){
        if (d->d_tag == DT_INIT_ARRAY)   arr = d->d_un.d_ptr;
        if (d->d_tag == DT_INIT_ARRAYSZ) sz  = d->d_un.d_val;
    }
    if (!arr) return 1;
    if (arr < base) arr += base;               // glibc muze/nemusi mit hodnotu uz posunutou
    void (**fn)(void) = (void (**)(void))arr;
    size_t n = sz / sizeof(*fn);
    printf("[INIT] volam %u C++ konstruktoru\n", (unsigned)n); FL();
    for (size_t i = 0; i < n; i++)
        if (fn[i] && fn[i] != noop_ctor && (uintptr_t)fn[i] != (uintptr_t)-1) fn[i]();
    // tabulka je po relokaci read-only (RELRO) -> docasne povolit zapis
    uintptr_t pg = arr & ~(uintptr_t)4095, end = (arr + sz + 4095) & ~(uintptr_t)4095;
    if (mprotect((void*)pg, end - pg, PROT_READ | PROT_WRITE) == 0){
        for (size_t i = 0; i < n; i++) fn[i] = noop_ctor;
        mprotect((void*)pg, end - pg, PROT_READ);
    } else perror("[INIT] mprotect (konstruktory pobezi znovu po skonceni)");
    return 1;
}
static void run_cxx_ctors(void){
    static int done = 0;
    if (done) return;
    done = 1;
    dl_iterate_phdr(run_ctors_cb, (void*)run_cxx_ctors);
}

// Vsechen vystup (printf, perror, [CORE], [WATCHDOG]) navic do LOG_PATH -
// stahne se pres seriovou linku: client.py ACM0 pull /data/app/MAINAPP/gba.log
// Konzoli zachovame: stdout/stderr jdou pres "tee" (dup puvodniho fd 1 + log).
#define LOG_PATH "/data/app/MAINAPP/gba.log"
static void log_open(void){
    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return;
    int pfd[2];
    int con = dup(1);                          // puvodni konzole
    if (con < 0 || pipe(pfd) < 0){ dup2(fd, 1); dup2(fd, 2); close(fd); return; }
    pid_t pid = fork();
    if (pid == 0){                             // potomek = tee: pipe -> konzole + log
        close(pfd[1]);
        char buf[512]; int n;
        while ((n = read(pfd[0], buf, sizeof(buf))) > 0){
            write(con, buf, n);
            write(fd, buf, n);
            fsync(fd);                         // pri padu at je log kompletni
        }
        _exit(0);
    }
    close(pfd[0]); close(fd); close(con);
    if (pid < 0) return;
    dup2(pfd[1], 1); dup2(pfd[1], 2); close(pfd[1]);
    setvbuf(stdout, NULL, _IOLBF, 0);
}

void _init(void){
    log_open();
    run_cxx_ctors();
    printf("\n===== PAX GAME BOY GB/GBC/GBA %s =====\n", GBA_VERSION); FL();

    int fb_fd = open(FB_PATH, O_RDWR);
    if (fb_fd < 0){ perror("[FB] open"); return; }
    size_t fbsz = (size_t)SCREEN_WIDTH * SCREEN_HEIGHT * BPP;
    g_fb = mmap(0, fbsz, PROT_READ|PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (g_fb == MAP_FAILED){ perror("[FB] mmap"); close(fb_fd); return; }
    memset(g_fb, 0, fbsz);

    int kfd = kbd_open();
    printf("[KBD] %s\n", kfd >= 0 ? "OK" : "nedostupne"); FL();
    cfg_load();
    strcpy(g_dir, GAMES_DIR);           // start vzdy v lib/roms, na kartu pres zastupce [SD karta]
    sd_mount();
    printf("[CFG] otoceni %d, slozka %s, zvuk %d, hlasitost %d%%, GB jadro %s\n", g_rot, g_dir, g_sound, g_volume, g_gbcore ? "Gambatte" : "gnuboy"); FL();

    char path[512];
    while (main_menu(kfd, path, sizeof(path)))
        run_game(kfd, path);

    if (kfd >= 0) close(kfd);
    memset(g_fb, 0, fbsz);
    munmap(g_fb, fbsz);
    close(fb_fd);
    printf("[GBA] Konec.\n========================================\n"); FL();
}

int main(void){ _init(); return 0; }
