// genesis.c — PAX S920 frontend pro PicoDrive (Sega Mega Drive / Genesis)
// Milnik 1: OBRAZ. Zvuk zatim vypnuty (PicoIn.opt bez FM/PSG).
//
// Model stejny jako AI/demo.c:
//   _init() = vstupni bod (vola Loader), /dev/fb 320x240 RGB565, /dev/tty0 vstup.
// PicoDrive kresli primo do naseho radkoveho bufferu pres PicoDrawSetOutBuf().
//
// Vstup: /dev/tty0 dava jen stisky (ne drzeni), takze "pulzni" zapadka -
//        stisk podrzi tlacitko KEY_HOLD snimku. Plne ovladani pozdeji.

#define _GNU_SOURCE        // dl_iterate_phdr, struct dl_phdr_info
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <linux/input.h>   // struct input_event
#include <sys/soundcard.h> // OSS /dev/snd/dsp
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/time.h>
#include <signal.h>
#include <ucontext.h>
#include <sys/stat.h>
#include <dirent.h>
#include <strings.h>
#include <dlfcn.h>          // jen RTLD_LAZY (dlopen se hleda za behu, viz dl_find)
#include <link.h>           // dl_iterate_phdr

#include "pico/pico_types.h"   // s16/s32/u16 pouzivane v pico.h
#include "pico/pico.h"
#include "pico/pico_int.h"     // interni stav: Pico.video, PicoMem.cram/vram (diagnostika)
#include "font8x8_basic.h"     // 8x8 ASCII font pro selector menu

typedef uint16_t color_t;      // RGB565 pixel

// ---- displej (stejne jako demo.c) ----
#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#define BPP           2
#define FB_PATH       "/dev/fb"
#define KEYPAD_PATH   "/dev/keypad"   // PAX keypad, linuxove input_event (z PMI-80/pax.c)
#define ROM_PATH      "/data/app/MAINAPP/game.md"

// ---- Genesis tlacitka, format pad = MXYZ SACB RLDU ----
#define GP_UP    (1<<0)
#define GP_DOWN  (1<<1)
#define GP_LEFT  (1<<2)
#define GP_RIGHT (1<<3)
#define GP_B     (1<<4)
#define GP_C     (1<<5)
#define GP_A     (1<<6)
#define GP_START (1<<7)

// ---- scankody PAX klavesnice (z PMI-80/AI/pax.c event()) ----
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

static inline void FL(void){ fflush(stdout); }

// ---- watchdog: po timeoutu vypise program counter (kde to visi) a skonci ----
static void watchdog_handler(int sig, siginfo_t *si, void *uc){
    (void)sig; (void)si;
    ucontext_t *u = (ucontext_t*)uc;
    unsigned long pc = (unsigned long)u->uc_mcontext.arm_pc;
    unsigned long lr = (unsigned long)u->uc_mcontext.arm_lr;
    const char msg1[] = "\n[WATCHDOG] ZASEK! pc=0x";
    char buf[32]; int n = 0;
    write(1, msg1, sizeof(msg1)-1);
    for (int i = 28; i >= 0; i -= 4){ buf[n++] = "0123456789abcdef"[(pc >> i) & 0xF]; }
    buf[n++] = ' '; buf[n++]='l'; buf[n++]='r'; buf[n++]='='; buf[n++]='0'; buf[n++]='x';
    for (int i = 28; i >= 0; i -= 4){ buf[n++] = "0123456789abcdef"[(lr >> i) & 0xF]; }
    buf[n++] = '\n';
    write(1, buf, n);
    // vypis mapovani pameti - podle nej zaradime pc/lr do konkretni knihovny
    const char hdr[] = "[WATCHDOG] /proc/self/maps:\n";
    write(1, hdr, sizeof(hdr)-1);
    int mf = open("/proc/self/maps", O_RDONLY);
    if (mf >= 0){
        char mb[1024]; int r;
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
    alarm(secs);
}

// ================= platformni funkce ktere PicoDrive vyzaduje =================
void lprintf(const char *fmt, ...){
    va_list ap; va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap); fflush(stdout);
}
void cache_flush_d_inval_i(void *start, void *end){ (void)start; (void)end; }
void *plat_mmap(unsigned long addr, size_t size, int need_exec, int is_fixed){
    (void)addr; (void)need_exec; (void)is_fixed;
    void *p = mmap(0, size, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    return (p == MAP_FAILED) ? NULL : p;
}
void *plat_mremap(void *ptr, size_t oldsize, size_t newsize){
    void *p = plat_mmap(0, newsize, 0, 0);
    if (p && ptr){ memcpy(p, ptr, oldsize < newsize ? oldsize : newsize); munmap(ptr, oldsize); }
    return p;
}
void plat_munmap(void *ptr, size_t size){ if (ptr) munmap(ptr, size); }
void *plat_mem_get_for_drc(size_t size){ (void)size; return NULL; }
int   plat_mem_set_exec(void *ptr, size_t size){ (void)ptr; (void)size; return 0; }
void  emu_video_mode_change(int start_line, int line_count, int start_col, int col_count){
    printf("[GEN] video mode: line %d+%d col %d+%d\n", start_line, line_count, start_col, col_count); FL();
}
void  emu_32x_startup(void){}
// MCD MP3 (nepouzivame)
int  mp3_get_bitrate(void *f, int size){ (void)f; (void)size; return 0; }
void mp3_start_play(void *f, int pos){ (void)f; (void)pos; }
void mp3_update(int *buffer, int length, int stereo){ (void)buffer; (void)length; (void)stereo; }

// ================= stuby pro vyrezane casti (32X/SMS/MCD-ogg/vgm/zip/savestate) =====
// Nikdy se nevolaji pri cistem MD behu bez zvuku-logu a bez savestate; staci existovat.
void Pico32xPrepare(void){}
unsigned int PicoRead8_32x(unsigned int a){ (void)a; return 0; }
unsigned int PicoRead16_32x(unsigned int a){ (void)a; return 0; }
void PicoWrite8_32x(unsigned int a, unsigned int d){ (void)a; (void)d; }
void PicoWrite16_32x(unsigned int a, unsigned int d){ (void)a; (void)d; }
void PicoPrepareMS(void){}
int  ogg_get_length(void *f){ (void)f; return 0; }
void ogg_start_play(void *f, int off){ (void)f; (void)off; }
void ogg_stop_play(void){}
void ogg_update(s32 *buf, int len, int stereo){ (void)buf; (void)len; (void)stereo; }
int  seekcompresszip(void *zip, void *ent){ (void)zip; (void)ent; return -1; }
void vgm_finish(void){}
void vgm_frame(void){}
int  vgm_load(void){ return -1; }
void vgm_reset(void){}
carthw_state_chunk *carthw_chunks = NULL;  // normalne z state.c (savestate)
void (*PicoLoadStateHook)(void) = NULL;    // kontroluje se na NULL

// ================= framebuffer + keypad (/dev/keypad, input_event) =================
static int kbd_open(void){
    printf("[KBD] open %s ...\n", KEYPAD_PATH); FL();
    int fd = open(KEYPAD_PATH, O_RDWR | O_NONBLOCK);
    if (fd < 0){
        printf("[KBD] open selhal (errno pres perror), pokracuji bez klavesnice.\n"); FL();
        perror("[KBD] open"); return -1;
    }
    printf("[KBD] open OK fd=%d\n", fd); FL();
    return fd;
}
static void kbd_close(int fd){ if (fd >= 0) close(fd); }

// ---- konfigurace: mapovani klaves + zvuk, ulozena v CFG_PATH ----
// Akce = bity Genesis padu (MXYZ SACB RLDU). key[] = scankod PAX klavesy (0 = nic).
#define CFG_PATH "/data/app/MAINAPP/genesis.cfg"
#define CFG_MAGIC 0x47454E31   // "GEN1"
enum { A_UP, A_DOWN, A_LEFT, A_RIGHT, A_A, A_B, A_C, A_X, A_Y, A_Z, A_START, NACT };
static const char *ACT_NAME[NACT] = { "Nahoru","Dolu","Vlevo","Vpravo","A","B","C","X","Y","Z","START" };
static const int   ACT_BIT[NACT]  = { 0, 1, 2, 3, 6, 4, 5, 10, 9, 8, 7 };
static const int   ACT_DEFAULT[NACT] = {
    SC_6, SC_4, SC_2, SC_8,        // pohyb: 6 nahoru, 4 dolu, 2 vlevo, 8 vpravo
    SC_1, SC_7, SC_FUNC,           // A B C
    SC_3, SC_9, SC_5,              // X Y Z
    SC_ENTER };                    // START = zeleny
static struct {
    int magic;
    int key[NACT];
    int sound;      // 0/1
    int volume;     // 0..200 %
    int pad6;       // 1 = 6tlacitkovy ovladac, 0 = 3tlacitkovy
} g_cfg;

static void cfg_defaults(void){
    g_cfg.magic = CFG_MAGIC;
    for (int i = 0; i < NACT; i++) g_cfg.key[i] = ACT_DEFAULT[i];
    g_cfg.sound = 1; g_cfg.volume = 100; g_cfg.pad6 = 1;
}
static void cfg_load(void){
    cfg_defaults();
    int fd = open(CFG_PATH, O_RDONLY);
    if (fd < 0) return;
    __typeof__(g_cfg) c;
    int rd = read(fd, &c, sizeof(c));
    close(fd);
    if (rd == (int)sizeof(c) && c.magic == CFG_MAGIC && c.volume >= 0 && c.volume <= 200){
        g_cfg = c;
        printf("[CFG] nacteno %s\n", CFG_PATH); FL();
    }
}
static void cfg_save(void){
    int fd = open(CFG_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0){ perror("[CFG] save"); return; }
    write(fd, &g_cfg, sizeof(g_cfg));
    close(fd);
    printf("[CFG] ulozeno\n"); FL();
}

// jmeno klavesy pro zobrazeni (8 rotujicich bufferu -> lze volat vickrat v jednom printf)
static const char *key_name(int code){
    static char bufs[8][8]; static int bi = 0;
    char *buf = bufs[bi++ & 7];
    if (code >= SC_1 && code <= SC_9){ buf[0] = '1' + (code - SC_1); buf[1] = 0; return buf; }
    switch (code){
        case 0:        return "-";
        case SC_0:     return "0";
        case SC_ENTER: return "Zel";
        case SC_FUNC:  return "F";
        case 14:       return "<";
        case 69:       return "Alpha";
    }
    snprintf(buf, 8, "#%d", code);
    return buf;
}

// scankod -> maska bitu Genesis padu (jedna klavesa muze ovladat i vic akci)
static int scancode_to_mask(int code){
    int m = 0;
    for (int i = 0; i < NACT; i++) if (g_cfg.key[i] == code) m |= 1 << ACT_BIT[i];
    return m;
}

// Tlacitko je drzene od stisku (val=1) do uvolneni (val=0) - drzeni funguje.
// Navic min. podrzeni HOLD_FRAMES snimku: kratke tuknuti (stisk+uvolneni v jednom
// snimku) se tak neztrati. Autorepeat (val=2) drzeni obnovuje.
// Kazda udalost se loguje s casem -> pres telnet je videt, co keypad posila.
#define HOLD_FRAMES 8
static int g_hold[12];                   // odpocet minimalniho podrzeni
static int g_down[12];                   // skutecne drzeno (mezi val=1 a val=0)
static unsigned long g_kbd_events = 0;   // diagnostika
static int g_last_code = -1;             // posledni stisknuta klavesa (pro nastaveni klaves)
static int kbd_pump(int fd){
    if (fd < 0) return 0;
    struct input_event ev;
    for (;;){
        int rd = read(fd, &ev, sizeof(ev));
        if (rd < (int)sizeof(ev)) break;   // nic dalsiho (nonblock)
        if (ev.type != EV_KEY) continue;   // jen klavesy
        if (ev.value < 0 || ev.value > 2) continue;  // divne udalosti
        g_kbd_events++;
        printf("[KBD] t=%ld.%03ld code=%d val=%d\n", (long)ev.time.tv_sec,
               (long)ev.time.tv_usec / 1000, ev.code, ev.value); FL();
        if (ev.code == SC_ESC){ if (ev.value == 1) return 1; continue; }  // cerveny X
        if (ev.value == 1) g_last_code = ev.code;
        int m = scancode_to_mask(ev.code);
        for (int bit = 0; bit < 12; bit++){
            if (!(m & (1 << bit))) continue;
            if (ev.value == 0) g_down[bit] = 0;
            else { g_down[bit] = 1; g_hold[bit] = HOLD_FRAMES; }
        }
    }
    return 0;
}
// zahodi vsechny cekajici udalosti a vynuluje stav tlacitek. Ceka, dokud keypad
// 150 ms mlci (max 1 s), aby se chytilo i opozdene uvolneni klavesy (napr. X).
static void kbd_flush(int fd){
    for (int b = 0; b < 12; b++) g_hold[b] = g_down[b] = 0;
    g_last_code = -1;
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
// sestavi pad z drzeni + min. podrzeni a dekrementuje
static unsigned short pad_from_hold(void){
    unsigned short pad = 0;
    for (int b = 0; b < 12; b++){
        if (g_down[b] || g_hold[b] > 0) pad |= (1 << b);
        if (g_hold[b] > 0) g_hold[b]--;
    }
    return pad;
}


// nacte cely soubor do malloc bufferu
static unsigned char *load_file(const char *path, int *size_out){
    int fd = open(path, O_RDONLY);
    if (fd < 0){ perror("[ROM] open"); return NULL; }
    off_t sz = lseek(fd, 0, SEEK_END); lseek(fd, 0, SEEK_SET);
    if (sz <= 0){ printf("[ROM] prazdny soubor\n"); close(fd); return NULL; }
    // PicoCartInsert zapisuje 4 bajty ZA romsize (+ mapovani muze cist dal) -> rezerva.
    unsigned char *buf = calloc(1, sz + 16);
    if (!buf){ perror("[ROM] malloc"); close(fd); return NULL; }
    int rd = 0;
    while (rd < sz){
        int r = read(fd, buf + rd, sz - rd);
        if (r <= 0) break;
        rd += r;
    }
    close(fd);
    *size_out = rd;
    return buf;
}

// blit 320x240 RGB565 radkoveho bufferu do framebufferu (1:1)
static color_t g_frame[SCREEN_WIDTH * SCREEN_HEIGHT]; // vystup jadra (320*240)

// ================= zvuk: /dev/snd/dsp (OSS) =================
// Nastaveno podle funkcniho pax_mp3radio: STEREO, 32000 Hz, blokujici zapis.
// (44100 PAX shazoval na mono; 32000 je "stabilni pro PAX".)
#define DSP_PATH "/dev/snd/dsp"
#define SND_RATE 32000
static int g_dsp_fd = -1;

static int audio_open(void){
    int fd = open(DSP_PATH, O_WRONLY);
    if (fd < 0) fd = open("/dev/dsp", O_WRONLY);
    if (fd < 0){ perror("[SND] open dsp"); return -1; }
    int fmt = AFMT_S16_LE;
    int ch  = 1;              // PAX DSP hlasi mono (ioctl vraci ch=1 i na zadost o 2)
    int rate = SND_RATE;
    ioctl(fd, SOUND_PCM_WRITE_BITS,     &fmt);
    ioctl(fd, SOUND_PCM_WRITE_CHANNELS, &ch);
    ioctl(fd, SOUND_PCM_WRITE_RATE,     &rate);
    printf("[SND] dsp: fmt=0x%x ch=%d rate=%d (pozadovano %d stereo)\n", fmt, ch, rate, SND_RATE); FL();
    return fd;
}

// callback z PicoFrame: len = pocet BAJTU (4B/stereo vzorek) v PicoIn.sndOut.
// Blokujici zapis (retry na EAGAIN/EINTR) - zaroven paci emulaci na realny cas zvuku.
static void audio_write(int len){
    if (g_dsp_fd < 0 || len <= 0) return;
    if (g_cfg.volume != 100){        // hlasitost: skalovani vzorku s orezem
        short *s = PicoIn.sndOut;
        for (int i = 0; i < len / 2; i++){
            int v = s[i] * g_cfg.volume / 100;
            s[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        }
    }
    const char *p = (const char*)PicoIn.sndOut;
    while (len > 0){
        int n = write(g_dsp_fd, p, len);
        if (n < 0){ if (errno == EINTR || errno == EAGAIN){ usleep(500); continue; } break; }
        if (n == 0){ usleep(500); continue; }
        len -= n; p += n;
    }
}

#define GEN_VERSION "v0.38-sdmark"

extern void PicoDraw2SetOutBuf(void *dest, int incr);  // "fast" renderer (draw2.c)
extern void Byteswap(void *dst, const void *src, int len);  // z cart.c

#define BMP_PATH "/data/app/MAINAPP/genesis.bmp"

// ================= SD karta (stejne jako GBAdev/gba.c) =================
// OsMount z /usr/lib/libosal.so; dlopen/dlsym NEimportujeme (GLIBC_2.34 -> Loader .so nenacte),
// adresy hledame za behu v nactene libdl.so.2 (dl_iterate_phdr + DT_HASH/DT_SYMTAB/DT_STRTAB).
#define SD_DIR     "/mnt/sdcard"
#define GEN_SD_DIR SD_DIR "/ROMGENESIS"         // hry Genesis na karte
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
    mkdir(GEN_SD_DIR, 0777);
    printf("[SD] karta v %s, hry v %s\n", SD_DIR, GEN_SD_DIR); FL();
}


// ---- seznam her: game1.md .. game6.md v PAXu + /mnt/sdcard/ROMGENESIS (.md .bin .gen) ----
// nazev z hlavicky ROM (0x150), jinak jmeno souboru
#define MAX_GAMES 40
static struct { char name[40]; char path[192]; char sd; } GAMES[MAX_GAMES];   // sd = hra z karty
static int NGAMES = 0;
static void add_game(const char *path, const char *fallback){
    if (NGAMES >= MAX_GAMES || strlen(path) >= sizeof(GAMES[0].path)) return;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return;
    unsigned char hdr[0x180];
    int rd = read(fd, hdr, sizeof(hdr));
    close(fd);
    char *name = GAMES[NGAMES].name;
    int n = 0;
    if (rd == (int)sizeof(hdr)){                 // mezinarodni nazev, 48 znaku
        for (int k = 0x150; k < 0x180 && n < 34; k++){
            char c = hdr[k];
            if (c < 32 || c > 126) c = ' ';
            if (c == ' ' && n == 0) continue;                       // uvodni mezery
            if (c == ' ' && n > 0 && name[n-1] == ' ') break;       // 2 mezery = konec nazvu
            name[n++] = c;
        }
        while (n > 0 && name[n-1] == ' ') n--;
    }
    if (n == 0) n = snprintf(name, 40, "%.34s", fallback);
    name[n] = 0;
    strcpy(GAMES[NGAMES].path, path);
    GAMES[NGAMES].sd = !strncmp(path, SD_DIR "/", strlen(SD_DIR) + 1);
    printf("[GEN] hra %d: %s (%s)\n", NGAMES + 1, name, path); FL();
    NGAMES++;
}
static int is_gen_rom(const char *n){
    const char *e = strrchr(n, '.');
    return e && (!strcasecmp(e, ".md") || !strcasecmp(e, ".bin") || !strcasecmp(e, ".gen"));
}
static int name_cmp(const void *a, const void *b){ return strcasecmp(*(char *const*)a, *(char *const*)b); }
static void scan_games(void){
    NGAMES = 0;
    for (int i = 1; i <= 6; i++){
        char path[48], fb[16];
        snprintf(path, sizeof(path), "/data/app/MAINAPP/game%d.md", i);
        snprintf(fb, sizeof(fb), "Hra %d", i);
        add_game(path, fb);
    }
    DIR *d = opendir(GEN_SD_DIR);
    if (!d) return;
    char *names[MAX_GAMES]; int nn = 0;
    struct dirent *de;
    while ((de = readdir(d)) && nn < MAX_GAMES)
        if (de->d_name[0] != '.' && is_gen_rom(de->d_name)) names[nn++] = strdup(de->d_name);
    closedir(d);
    qsort(names, nn, sizeof(names[0]), name_cmp);
    for (int i = 0; i < nn; i++){
        char path[192];
        snprintf(path, sizeof(path), "%s/%s", GEN_SD_DIR, names[i]);
        add_game(path, names[i]);
        free(names[i]);
    }
}

static inline color_t rgb565(int r, int g, int b){
    return (color_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// pozadi selectoru (nactene z BMP, vyskalovane na 320x240)
static color_t g_bg[SCREEN_WIDTH * SCREEN_HEIGHT];
static int g_bg_ok = 0;

// Nacte 24-bit BMP a nearest-neighbor vyskaluje na 320x240 do g_bg (upright, BGR->RGB565).
static void load_bmp_bg(const char *path){
    int size = 0;
    unsigned char *b = load_file(path, &size);
    if (!b || size < 54){ if (b) free(b); return; }
    if (b[0] != 'B' || b[1] != 'M'){ free(b); return; }
    unsigned off = b[10] | (b[11]<<8) | (b[12]<<16) | (b[13]<<24);
    int w = b[18] | (b[19]<<8) | (b[20]<<16) | (b[21]<<24);
    int h = b[22] | (b[23]<<8) | (b[24]<<16) | (b[25]<<24);
    int bpp = b[28] | (b[29]<<8);
    if (w <= 0 || h <= 0 || bpp != 24){ free(b); return; }
    int stride = ((w * 3 + 3) / 4) * 4;        // radky zarovnane na 4B
    for (int dy = 0; dy < SCREEN_HEIGHT; dy++){
        int sy = dy * h / SCREEN_HEIGHT;        // 0 = horni radek obrazu
        int filerow = (h - 1 - sy);             // BMP je ulozeny zdola nahoru
        for (int dx = 0; dx < SCREEN_WIDTH; dx++){
            int sx = dx * w / SCREEN_WIDTH;
            unsigned p = off + filerow * stride + sx * 3;
            int B = (p+2 < (unsigned)size) ? b[p]   : 0;
            int G = (p+2 < (unsigned)size) ? b[p+1] : 0;
            int R = (p+2 < (unsigned)size) ? b[p+2] : 0;
            g_bg[dy * SCREEN_WIDTH + dx] = rgb565(R, G, B);
        }
    }
    free(b);
    g_bg_ok = 1;
    printf("[BMP] pozadi nacteno %dx%d -> 320x240\n", w, h); FL();
}

// ---- text (font8x8) ----
static void draw_char(color_t *buf, int x, int y, char c, color_t col, int sc){
    if (c < 32 || c > 127) c = '?';
    const uint8_t *g = font8x8_basic[c - 32];
    for (int ry = 0; ry < 8; ry++)
        for (int rx = 0; rx < 8; rx++)
            if (g[ry] & (1 << rx))
                for (int yy = 0; yy < sc; yy++)
                    for (int xx = 0; xx < sc; xx++){
                        int px = x + rx*sc + xx, py = y + ry*sc + yy;
                        if (px >= 0 && px < SCREEN_WIDTH && py >= 0 && py < SCREEN_HEIGHT)
                            buf[py*SCREEN_WIDTH + px] = col;
                    }
}
static void draw_text(color_t *buf, int x, int y, const char *s, color_t col, int sc){
    for (; *s; s++){ draw_char(buf, x, y, *s, col, sc); x += 8*sc; }
}
// tmavy pruh pro citelnost textu
static void draw_bar(color_t *buf, int x, int y, int w, int h, color_t col){
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++){
        int px = x+xx, py = y+yy;
        if (px>=0 && px<SCREEN_WIDTH && py>=0 && py<SCREEN_HEIGHT) buf[py*SCREEN_WIDTH+px] = col;
    }
}

// otoceny blit do framebufferu (180° - rusi se s fyzickym drzenim PAXu)
static void present(color_t *fb){
    for (int i = 0; i < SCREEN_WIDTH*SCREEN_HEIGHT; i++)
        fb[i] = g_frame[(SCREEN_WIDTH*SCREEN_HEIGHT - 1) - i];
}

// ================= MENU =================
#define COL_SEL  rgb565(255,255,0)
#define COL_TXT  rgb565(230,230,230)
#define COL_HELP rgb565(200,200,200)
#define COL_BLK  rgb565(0,0,0)

// jeden radek menu (tmavy pruh, kurzor, text)
static void menu_row(int y, int sel, const char *txt){
    color_t c = sel ? COL_SEL : COL_TXT;
    draw_bar(g_frame, 20, y-2, 280, 12, COL_BLK);
    if (sel) draw_text(g_frame, 8, y, ">", c, 1);
    draw_text(g_frame, 24, y, txt, c, 1);
}
static void menu_bg(const char *title){
    if (g_bg_ok) memcpy(g_frame, g_bg, sizeof(g_frame));
    else memset(g_frame, 0, sizeof(g_frame));
    draw_bar(g_frame, 0, 0, SCREEN_WIDTH, 20, COL_BLK);
    draw_text(g_frame, 8, 3, title, COL_SEL, 2);
}
// stisknute (nove) bity padu od minuleho volani; -1 = cerveny X
static int menu_input(int kfd, unsigned short *prev){
    if (kbd_pump(kfd)) return -1;
    unsigned short pad = pad_from_hold();
    unsigned short pressed = pad & ~*prev; *prev = pad;
    return pressed;
}
#define M_UP     (1 << ACT_BIT[A_UP])
#define M_DOWN   (1 << ACT_BIT[A_DOWN])
#define M_LEFT   (1 << ACT_BIT[A_LEFT])
#define M_RIGHT  (1 << ACT_BIT[A_RIGHT])
#define M_OK     ((1 << ACT_BIT[A_A]) | (1 << ACT_BIT[A_START]))

// Obrazovka nastaveni klaves. Vyber akci, potvrd, stiskni novou klavesu.
// X = zpet (ulozi). Zelena klavesa (Enter) vzdy potvrzuje, at je mapovani jakekoli.
static void key_settings(color_t *fb, int kfd){
    enum { R_PAD6 = NACT, R_DEFAULT, R_BACK, NROWS };
    int cursor = 0, capture = 0;
    unsigned short prev = 0;
    kbd_flush(kfd);
    for (;;){
        int pressed = menu_input(kfd, &prev);
        if (pressed < 0){                        // X
            if (capture){ capture = 0; kbd_flush(kfd); prev = 0; continue; }
            break;
        }
        if (capture){
            if (g_last_code > 0){                // nova klavesa pro akci
                g_cfg.key[cursor] = g_last_code;
                capture = 0;
                kbd_flush(kfd); prev = 0;
            }
        } else {
            int ok = (pressed & M_OK) || g_last_code == SC_ENTER;
            g_last_code = -1;
            if (pressed & M_UP)   cursor = (cursor + NROWS - 1) % NROWS;
            if (pressed & M_DOWN) cursor = (cursor + 1) % NROWS;
            if (ok){
                if (cursor < NACT){ capture = 1; kbd_flush(kfd); prev = 0; }
                else if (cursor == R_PAD6) g_cfg.pad6 = !g_cfg.pad6;
                else if (cursor == R_DEFAULT){
                    for (int i = 0; i < NACT; i++) g_cfg.key[i] = ACT_DEFAULT[i];
                    g_cfg.pad6 = 1;
                }
                else break;                      // Zpet
            }
            if ((pressed & (M_LEFT | M_RIGHT)) && cursor == R_PAD6) g_cfg.pad6 = !g_cfg.pad6;
        }

        menu_bg("KLAVESY");
        char line[48];
        int y = 26;
        for (int i = 0; i < NROWS; i++){
            if (i < NACT){
                if (capture && i == cursor)
                    snprintf(line, sizeof(line), "%-7s : stiskni klavesu...", ACT_NAME[i]);
                else
                    snprintf(line, sizeof(line), "%-7s : %s", ACT_NAME[i], key_name(g_cfg.key[i]));
            }
            else if (i == R_PAD6)
                snprintf(line, sizeof(line), "Ovladac: %s", g_cfg.pad6 ? "6 tlacitek" : "3 tlacitka");
            else if (i == R_DEFAULT) snprintf(line, sizeof(line), "Vychozi klavesy");
            else snprintf(line, sizeof(line), "Zpet");
            menu_row(y, i == cursor, line);
            y += 14;
        }
        draw_bar(g_frame, 0, SCREEN_HEIGHT-12, SCREEN_WIDTH, 12, COL_BLK);
        draw_text(g_frame, 4, SCREEN_HEIGHT-10,
                  capture ? "Stiskni novou klavesu, X = zrusit" : "Zel/A = zmenit   X = zpet a ulozit",
                  COL_HELP, 1);
        present(fb);
        usleep(20000);
    }
    cfg_save();
    kbd_flush(kfd);
}

// Hlavni menu. Vraci index hry ke spusteni (0..NGAMES-1), nebo -1 = konec.
static int selector(color_t *fb, int kfd){
    const int R_KEYS = NGAMES, R_SOUND = NGAMES + 1, R_VOL = NGAMES + 2, NROWS = NGAMES + 3;
    static int cursor = 0;          // pamatuje si posledni volbu
    static int top = 0;             // prvni zobrazena hra (posouvani seznamu)
    const int VIS = 6;              // her na obrazovku (zbytek se posouva)
    if (cursor >= NROWS) cursor = 0;
    unsigned short prev = 0;
    int dirty = 0;                  // zmena zvuku -> ulozit
    kbd_flush(kfd);                 // vycisti vstup (zbytky z predchozi hry)

    for (;;){
        int pressed = menu_input(kfd, &prev);
        if (pressed < 0){ if (dirty) cfg_save(); return -1; }   // cerveny X = konec
        int ok = (pressed & M_OK) || g_last_code == SC_ENTER;
        g_last_code = -1;

        if (pressed & M_UP)   cursor = (cursor + NROWS - 1) % NROWS;
        if (pressed & M_DOWN) cursor = (cursor + 1) % NROWS;
        int lr = (pressed & M_LEFT) ? -1 : (pressed & M_RIGHT) ? 1 : 0;
        if (cursor == R_SOUND && (lr || ok)){ g_cfg.sound = !g_cfg.sound; dirty = 1; }
        if (cursor == R_VOL && lr){
            g_cfg.volume += lr * 10;
            if (g_cfg.volume < 0)   g_cfg.volume = 0;
            if (g_cfg.volume > 200) g_cfg.volume = 200;
            dirty = 1;
        }
        if (ok && cursor < NGAMES){ if (dirty) cfg_save(); return cursor; }
        if (ok && cursor == R_KEYS){ key_settings(fb, kfd); prev = 0; continue; }

        menu_bg("VYBER HRU");
        char line[48];
        int y = 34;
        if (cursor < NGAMES){
            if (cursor < top) top = cursor;
            if (cursor >= top + VIS) top = cursor - VIS + 1;
        }
        for (int i = top; i < NGAMES && i < top + VIS; i++){
            char row[48];
            snprintf(row, sizeof(row), "%s%s%s", (i == top && top > 0) ? "^ " :
                     (i == top + VIS - 1 && i < NGAMES - 1) ? "v " : "",
                     GAMES[i].sd ? "SD " : "", GAMES[i].name);
            menu_row(y, cursor == i, row); y += 16;
        }
        y += 6;
        menu_row(y, cursor == R_KEYS, "Nastaveni klaves"); y += 16;
        snprintf(line, sizeof(line), "Zvuk: %s", g_cfg.sound ? "ZAP" : "VYP");
        menu_row(y, cursor == R_SOUND, line); y += 16;
        snprintf(line, sizeof(line), "Hlasitost: < %d%% >", g_cfg.volume);
        menu_row(y, cursor == R_VOL, line);

        // napoveda ovladani podle aktualniho mapovani
        draw_bar(g_frame, 0, SCREEN_HEIGHT-48, SCREEN_WIDTH, 48, COL_BLK);
        snprintf(line, sizeof(line), "MENU: %s/%s vyber, %s/Zel potvrdit",
                 key_name(g_cfg.key[A_UP]), key_name(g_cfg.key[A_DOWN]), key_name(g_cfg.key[A_A]));
        draw_text(g_frame, 4, SCREEN_HEIGHT-46, line, COL_SEL, 1);
        // ^ nahoru, v dolu, < vlevo, > vpravo
        int n = snprintf(line, sizeof(line), "Pohyb: ^%s", key_name(g_cfg.key[A_UP]));
        n += snprintf(line + n, sizeof(line) - n, " v%s", key_name(g_cfg.key[A_DOWN]));
        n += snprintf(line + n, sizeof(line) - n, " <%s", key_name(g_cfg.key[A_LEFT]));
        n += snprintf(line + n, sizeof(line) - n, " >%s", key_name(g_cfg.key[A_RIGHT]));
        snprintf(line + n, sizeof(line) - n, "  START=%s", key_name(g_cfg.key[A_START]));
        draw_text(g_frame, 4, SCREEN_HEIGHT-34, line, COL_HELP, 1);
        n = 0;
        for (int i = A_A; i <= A_Z; i++)
            n += snprintf(line + n, sizeof(line) - n, "%s=%s ", ACT_NAME[i], key_name(g_cfg.key[i]));
        draw_text(g_frame, 4, SCREEN_HEIGHT-22, line, COL_HELP, 1);
        draw_text(g_frame, 4, SCREEN_HEIGHT-10, "Cervene X = konec (ve hre zpet do menu)", COL_HELP, 1);

        present(fb);
        usleep(20000);  // ~50 Hz
    }
}

// ================= SPUSTENI HRY =================
// Vraci 0 (hrac dal X -> zpet do selectoru). PicoInit/Exit per hra.
static int run_game(color_t *fb, size_t fbsz, int kfd, const char *rom_path){
    int sound_on = g_cfg.sound;
    printf("[GEN] Spoustim: %s (zvuk=%d)\n", rom_path, sound_on); FL();

    int rom_size = 0;
    unsigned char *rom = load_file(rom_path, &rom_size);
    if (!rom){ printf("[GEN] CHYBA: ROM nenactena.\n"); FL(); return 0; }
    printf("[GEN] ROM %d B\n", rom_size); FL();

    g_dsp_fd = -1;
    if (sound_on){
        g_dsp_fd = audio_open();
        printf("[SND] %s\n", g_dsp_fd >= 0 ? "zapnuto" : "nedostupne"); FL();
    }

    static short snd_buf[4096];
    PicoIn.opt = POPT_EN_Z80 | POPT_ACC_SPRITES;
    if (g_dsp_fd >= 0) PicoIn.opt |= POPT_EN_PSG | POPT_EN_STEREO | POPT_EN_FM;
    PicoIn.sndRate = SND_RATE;
    PicoIn.sndOut = snd_buf;
    PicoIn.writeSound = (g_dsp_fd >= 0) ? audio_write : NULL;
    PicoInit();

    Byteswap(rom, rom, rom_size);                  // nutne (jinak 68000 faultuje)
    watchdog_arm(5);
    if (PicoCartInsert(rom, rom_size, NULL)){
        printf("[GEN] CHYBA: PicoCartInsert\n"); FL();
        alarm(0); PicoExit(); if (g_dsp_fd>=0) close(g_dsp_fd); free(rom); return 0;
    }
    alarm(0);
    PicoDrawSetOutFormat(PDF_RGB555, 0);
    PicoPower();
    PicoSetInputDevice(0, g_cfg.pad6 ? PICO_INPUT_PAD_6BTN : PICO_INPUT_PAD_3BTN);
    PicoLoopPrepare();
    kbd_flush(kfd);                 // vycisti vstup (stisk z menu)

    for (;;){
        struct timeval fstart; gettimeofday(&fstart, NULL);
        if (kbd_pump(kfd)){ printf("[GEN] X -> zpet do menu\n"); FL(); break; }
        PicoIn.pad[0] = pad_from_hold();

        memset(g_frame, 0, fbsz);
        int width  = (Pico.video.reg[12] & 1) ? 320 : 256;
        int height = (Pico.video.reg[1]  & 8) ? 240 : 224;
        int xoff = (SCREEN_WIDTH  - width)  / 2;  if (xoff < 0) xoff = 0;
        int yoff = (SCREEN_HEIGHT - height) / 2;  if (yoff < 0) yoff = 0;
        PicoIn.skipFrame = 0;
        PicoDrawSetOutBuf(g_frame + yoff*SCREEN_WIDTH + xoff, SCREEN_WIDTH * BPP);
        PicoFrame();
        present(fb);

        if (g_dsp_fd < 0){  // bez zvuku pacujeme sami
            long target_us = Pico.m.pal ? 20000 : 16667;
            struct timeval fend; gettimeofday(&fend, NULL);
            long spent = (fend.tv_sec-fstart.tv_sec)*1000000L + (fend.tv_usec-fstart.tv_usec);
            if (spent < target_us) usleep(target_us - spent);
        }
    }

    kbd_flush(kfd);                 // vycisti vstup (X a zbytky ze hry)
    PicoCartInsert(NULL, 0, NULL);
    PicoExit();
    if (g_dsp_fd >= 0){ close(g_dsp_fd); g_dsp_fd = -1; }
    free(rom);
    return 0;
}

// Vsechen vystup (printf, perror, [CORE], [WATCHDOG]) navic do LOG_PATH -
// stahne se pres seriovou linku: client.py ACM0 pull /data/app/MAINAPP/genesis.log
// Konzoli zachovame: stdout/stderr jdou pres "tee" (dup puvodniho fd 1 + log).
#define LOG_PATH "/data/app/MAINAPP/genesis.log"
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
    printf("\n===== PAX GENESIS (PicoDrive) %s =====\n", GEN_VERSION); FL();

    int fb_fd = open(FB_PATH, O_RDWR);
    if (fb_fd < 0){ perror("[FB] open"); return; }
    size_t fbsz = (size_t)SCREEN_WIDTH * SCREEN_HEIGHT * BPP;
    color_t *fb = mmap(0, fbsz, PROT_READ|PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb == MAP_FAILED){ perror("[FB] mmap"); close(fb_fd); return; }

    int kfd = kbd_open();
    printf("[KBD] %s\n", kfd >= 0 ? "OK" : "nedostupne"); FL();

    load_bmp_bg(BMP_PATH);
    cfg_load();
    sd_mount();
    scan_games();

    for (;;){
        int g = selector(fb, kfd);
        if (g < 0){ printf("[GEN] Konec.\n"); FL(); break; }
        run_game(fb, fbsz, kfd, GAMES[g].path);
    }

    kbd_close(kfd);
    munmap(fb, fbsz);
    close(fb_fd);
    printf("========================================\n"); FL();
}

int main(void){ _init(); return 0; }
