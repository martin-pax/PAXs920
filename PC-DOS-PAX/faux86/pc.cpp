// pc.cpp — PAX S920 frontend pro Faux86-remake (PC XT, 8088/V20, CGA/EGA/VGA, PC speaker + AdLib)
//
// Model stejny jako AI/genesis.c:
//   _init() = vstupni bod (vola Loader), /dev/fb 320x240 RGB565 (blit otoceny o 180°),
//   /dev/keypad input_event, /dev/snd/dsp OSS S16_LE mono 32000 Hz.
//
// POZOR: knihovna se linkuje s -nostartfiles, nas _init() je DT_INIT a bezi DRIV nez
// .init_array -> zadne globalni C++ objekty s konstruktorem. Vse se vytvari pres new v _init().
// Jadro Faux86 nema globalni konstruktory (overeno: zadne _GLOBAL__sub_I).
//
// Ovladani:
//   cervene X   = pauza/menu (pokracovat, profil klaves, disketa A:, Ctrl+Alt+Del, konec)
//   FUNC        = klavesnice na obrazovce (OSK): 6/4/2/8 pohyb, 5/Zel stisk (drzi se dokud drzis),
//                 Shf/Ctl/Alt jsou "lepive", Alpha = OSK nahoru/dolu, FUNC/X = zavrit
//   ostatni     = podle profilu klaves (PAX klavesa -> PC scankod), 4 profily, ulozene v pc.cfg

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <linux/input.h>   // struct input_event
#include <sys/soundcard.h> // OSS /dev/snd/dsp
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>

#include "VM.h"
#include "DriveManager.h"
#include "font8x8_basic.h"

using namespace Faux86;

#define PC_VERSION "v0.1"

typedef uint16_t color_t;

// ---- displej / zarizeni ----
#define SCREEN_WIDTH  320
#define SCREEN_HEIGHT 240
#ifndef FB_PATH                        // PC_HOSTTEST build si cesty prepisuje
#define FB_PATH       "/dev/fb"
#endif
#define KEYPAD_PATH   "/dev/keypad"
#define DSP_PATH      "/dev/snd/dsp"
#define SND_RATE      32000

// ---- soubory na PAXu: adresar pc/ (zalozit pres telnet: mkdir /data/app/MAINAPP/pc ;) ----
#ifndef DIR_APP
#define DIR_APP   "/data/app/MAINAPP/pc/"
#endif
#define BIOS_PATH DIR_APP "pc_bios.bin"     // pcxtbios.bin (8 KB)
#define VROM_PATH DIR_APP "pc_video.bin"    // videorom.bin (VGA BIOS)
#define CHAR_PATH DIR_APP "pc_ascii.dat"    // asciivga.dat
#define BASIC_PATH DIR_APP "pc_basic.bin"   // rombasic.bin (nepovinne)
#define CFG_PATH  DIR_APP "pc.cfg"

// ---- scankody PAX klavesnice ----
#define SC_1     2
#define SC_9     10
#define SC_0     11
#define SC_ENTER 28
#define SC_BACK  14    // zluta '<'
#define SC_ALPHA 69
#define SC_FUNC  102   // OSK
#define SC_ESC   223   // cervene X -> pauza

static inline void FL(void){ fflush(stdout); }

static uint64_t now_ms(void){
    struct timeval tv; gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

// ================= C++ runtime bez libstdc++ =================
void *operator new(size_t n){ void *p = calloc(1, n ? n : 1); if (!p){ printf("[PC] new: malo pameti (%u)\n", (unsigned)n); FL(); } return p; }
void *operator new[](size_t n){ return operator new(n); }
void operator delete(void *p){ free(p); }
void operator delete[](void *p){ free(p); }
void operator delete(void *p, size_t){ free(p); }
void operator delete[](void *p, size_t){ free(p); }
extern "C" void __cxa_pure_virtual(void){ printf("[PC] pure virtual!\n"); FL(); abort(); }

// ================= PC klavesy (XT set 1) a rozlozeni OSK =================
struct PcKey { const char *label; uint8_t sc; };
#define OSK_ROWS 7
#define OSK_COLS 12
static const PcKey OSK[OSK_ROWS][OSK_COLS] = {
    { {"Esc",0x01},{"F1",0x3B},{"F2",0x3C},{"F3",0x3D},{"F4",0x3E},{"F5",0x3F},{"F6",0x40},{"F7",0x41},{"F8",0x42},{"F9",0x43},{"F10",0x44},{"Del",0x53} },
    { {"1",0x02},{"2",0x03},{"3",0x04},{"4",0x05},{"5",0x06},{"6",0x07},{"7",0x08},{"8",0x09},{"9",0x0A},{"0",0x0B},{"-",0x0C},{"=",0x0D} },
    { {"Q",0x10},{"W",0x11},{"E",0x12},{"R",0x13},{"T",0x14},{"Y",0x15},{"U",0x16},{"I",0x17},{"O",0x18},{"P",0x19},{"[",0x1A},{"]",0x1B} },
    { {"A",0x1E},{"S",0x1F},{"D",0x20},{"F",0x21},{"G",0x22},{"H",0x23},{"J",0x24},{"K",0x25},{"L",0x26},{";",0x27},{"'",0x28},{"Ent",0x1C} },
    { {"Z",0x2C},{"X",0x2D},{"C",0x2E},{"V",0x2F},{"B",0x30},{"N",0x31},{"M",0x32},{",",0x33},{".",0x34},{"/",0x35},{"\\",0x2B},{"Bks",0x0E} },
    { {"Shf",0x2A},{"Ctl",0x1D},{"Alt",0x38},{"Spc",0x39},{"Tab",0x0F},{"`",0x29},{"Cap",0x3A},{"Ins",0x52},{"Hom",0x47},{"End",0x4F},{"PgU",0x49},{"PgD",0x51} },
    { {"Up",0x48},{"Dn",0x50},{"Lf",0x4B},{"Rt",0x4D},{"Num",0x45},{"Scr",0x46},{"*",0x37},{"K-",0x4A},{"K+",0x4E},{"K5",0x4C},{"RSh",0x36},{"-",0} },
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
static const char *PK_NAME[NPK] = { "1","2","3","4","5","6","7","8","9","0","Zel","<","Alpha" };
static int pk_index(int code){ for (int i = 0; i < NPK; i++) if (PK_CODE[i] == code) return i; return -1; }

#define NPROF 4
#define CFG_MAGIC 0x50435831   // "PCX1"
enum { SND_OFF, SND_SPK, SND_ADLIB };
static const char *SND_NAME[] = { "VYP", "PC repro", "repro+AdLib" };

static struct {
    int magic;
    char name[NPROF][12];
    uint8_t map[NPROF][NPK];    // PAX klavesa -> PC scankod
    int profile;
    char imgA[48], imgC[48];    // jmena souboru v DIR_APP ("" = zadny)
    int boot_c;                 // 1 = bootovat z C:, 0 = z A:
    int sound;                  // SND_*
    int volume;                 // 0..200 %
    int cpu;                    // CPU_TYPE_8086 / 186 / V20
} g_cfg;

// vychozi profily (displej otoceny: 6 nahoru, 4 dolu, 2 vlevo, 8 vpravo - jako genesis)
static const uint8_t PROF_DEFAULT[NPROF][NPK] = {
    // DOS: cisla pisou cisla, Zel=Enter, <=Backspace, Alpha=Esc
    { 0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B, 0x1C,0x0E,0x01 },
    // Hra (sipky): 6^ 4v 2< 8>, 5=Mezernik, 1=Ctrl, 3=Alt, 7=Enter, 9=Y, 0=N, Alpha=Esc
    { 0x1D,0x4B,0x38,0x50,0x39,0x48,0x1C,0x4D,0x15,0x31, 0x1C,0x0E,0x01 },
    // Hra (QAOP): 6=Q 4=A 2=O 8=P, 5=Mezernik
    { 0x1D,0x18,0x38,0x1E,0x39,0x10,0x1C,0x19,0x15,0x31, 0x1C,0x0E,0x01 },
    // Hra (F klavesy): 1..0 = F1..F10
    { 0x3B,0x3C,0x3D,0x3E,0x3F,0x40,0x41,0x42,0x43,0x44, 0x1C,0x0E,0x01 },
};
static const char *PROF_NAME_DEFAULT[NPROF] = { "DOS", "Sipky", "QAOP", "F1-F10" };

static void cfg_profile_default(int p){
    memcpy(g_cfg.map[p], PROF_DEFAULT[p], NPK);
    snprintf(g_cfg.name[p], sizeof(g_cfg.name[p]), "%s", PROF_NAME_DEFAULT[p]);
}
static void cfg_defaults(void){
    memset(&g_cfg, 0, sizeof(g_cfg));
    g_cfg.magic = CFG_MAGIC;
    for (int p = 0; p < NPROF; p++) cfg_profile_default(p);
    g_cfg.profile = 0;
    g_cfg.imgC[0] = 0;                  // HDD obraz se na PAX nevejde -> bez C:
    strcpy(g_cfg.imgA, "pc_fd.img");
    g_cfg.boot_c = 0;
    g_cfg.sound = SND_SPK;
    g_cfg.volume = 100;
    g_cfg.cpu = CPU_TYPE_V20;
}
static void cfg_load(void){
    cfg_defaults();
    int fd = open(CFG_PATH, O_RDONLY);
    if (fd < 0) return;
    __typeof__(g_cfg) c;
    int rd = read(fd, &c, sizeof(c));
    close(fd);
    if (rd == (int)sizeof(c) && c.magic == CFG_MAGIC && c.profile >= 0 && c.profile < NPROF){
        g_cfg = c;
        g_cfg.imgA[sizeof(g_cfg.imgA)-1] = g_cfg.imgC[sizeof(g_cfg.imgC)-1] = 0;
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

// ---- seznam obrazu disku (*.img / *.ima v DIR_APP) ----
#define MAX_IMGS 32
static char g_imgs[MAX_IMGS][48];
static int  g_nimgs = 0;
static void scan_images(void){
    g_nimgs = 0;
    DIR *d = opendir(DIR_APP);
    if (!d){ perror("[IMG] opendir"); return; }
    struct dirent *e;
    while ((e = readdir(d)) && g_nimgs < MAX_IMGS){
        int n = strlen(e->d_name);
        if (n < 5 || n >= 48) continue;
        const char *ext = e->d_name + n - 4;
        if (strcasecmp(ext, ".img") && strcasecmp(ext, ".ima")) continue;
        strcpy(g_imgs[g_nimgs++], e->d_name);
    }
    closedir(d);
    // serazeni (insertion sort, je jich malo)
    for (int i = 1; i < g_nimgs; i++)
        for (int j = i; j > 0 && strcmp(g_imgs[j-1], g_imgs[j]) > 0; j--){
            char t[48]; strcpy(t, g_imgs[j]); strcpy(g_imgs[j], g_imgs[j-1]); strcpy(g_imgs[j-1], t);
        }
    printf("[IMG] nalezeno %d obrazu\n", g_nimgs); FL();
}
// posun vyberu obrazu o dir (-1/+1); "" (zadny) je pred prvnim
static void cycle_image(char *name, int dir){
    int cur = -1;
    for (int i = 0; i < g_nimgs; i++) if (!strcmp(g_imgs[i], name)) cur = i;
    cur += dir;
    if (cur < -1) cur = g_nimgs - 1;
    if (cur >= g_nimgs) cur = -1;
    if (cur < 0) name[0] = 0; else strcpy(name, g_imgs[cur]);
}

// ================= hostitelske rozhrani Faux86 =================
void Faux86::log(LogChannel channel, const char *message, ...){
    if (channel == LogVerbose) return;
    va_list ap; va_start(ap, message);
    vprintf(message, ap);
    va_end(ap);
    int n = strlen(message);
    if (n == 0 || message[n-1] != '\n') putchar('\n');
    FL();
}
// zakladni trida ma tyto virtualni metody deklarovane, ale nikde definovane
void Faux86::HostSystemInterface::init(VM *inVM){ vm = inVM; }
void Faux86::HostSystemInterface::resize(uint32_t, uint32_t){}

// disk/ROM soubor pres open/read/write (bez stdio, at nezavisime na fopen64)
class PaxDisk : public DiskInterface {
public:
    PaxDisk(const char *path){
        fd = open(path, O_RDWR);
        if (fd < 0) fd = open(path, O_RDONLY);       // ROM / read-only obraz
        size = (fd >= 0) ? (uint64_t)lseek(fd, 0, SEEK_END) : 0;
        if (fd >= 0) lseek(fd, 0, SEEK_SET);
        printf("[DISK] %s: %s (%u B)\n", path, fd >= 0 ? "OK" : "CHYBI", (unsigned)size); FL();
    }
    virtual ~PaxDisk(){ if (fd >= 0) close(fd); }
    virtual int read(uint8_t *buf, unsigned count) override {
        int done = 0;
        while (done < (int)count){ int r = ::read(fd, buf + done, count - done); if (r <= 0) break; done += r; }
        return done;
    }
    virtual int write(const uint8_t *buf, unsigned count) override {
        int done = 0;
        while (done < (int)count){ int r = ::write(fd, buf + done, count - done); if (r <= 0) break; done += r; }
        return done;
    }
    virtual uint64_t seek(uint64_t off) override { return lseek(fd, (off_t)off, SEEK_SET) < 0 ? 1 : 0; }
    virtual uint64_t getSize() override { return size; }
    virtual bool isValid() override { return fd >= 0; }
private:
    int fd;
    uint64_t size;
};

// ---- obraz: jadro vola blit() s RGB565 framebufferem (typ. 720x400 text, 640x400 grafika) ----
static color_t g_emu[SCREEN_WIDTH * SCREEN_HEIGHT];   // zmenseny obraz PC
static color_t g_frame[SCREEN_WIDTH * SCREEN_HEIGHT]; // slozeny obraz (emu + OSK/menu)
static volatile int g_emu_dirty = 0;
static uint64_t now_us(void){ struct timeval tv; gettimeofday(&tv, NULL); return (uint64_t)tv.tv_sec * 1000000 + tv.tv_usec; }
// profil (vypis kazdych 5 s): kolik casu sezere co
static uint64_t g_perf_blit_us = 0, g_perf_blits = 0;
// rychly renderer v Video.cpp (compat/pax_render.inc) kresli rovnou sem
int g_pax_fast = 1;
uint16_t *g_pax_dst = g_emu;
void pax_frame_done(void){ g_emu_dirty = 1; g_perf_blits++; }
extern uint64_t g_perf_render_us;   // Video.cpp (-DPAX)
static int g_src_w = 0, g_src_h = 0;

// prumer dvou RGB565 pixelu
static inline color_t avg565(color_t a, color_t b){
    return (color_t)(((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1) + (a & b & 0x0821));
}

class PaxFrameBuffer : public FrameBufferInterface {
public:
    virtual RenderSurface *getSurface() override { return &surf; }
    virtual void setPalette(Palette *) override {}
    // zmenseni na 320x240 (cele PC 4:3 -> cely displej 4:3); 2x2 prumer kvuli citelnosti textu
    virtual void blit(uint16_t *pixels, int w, int h, int stride) override {
        if (w <= 0 || h <= 0) return;
        uint64_t t0 = now_us();
        g_src_w = w; g_src_h = h;
        int sp = stride / 2;
        // tabulky souradnic (ARM nema hw deleni -> zadne deleni na pixel)
        static int tw = -1, th = -1, xmap[SCREEN_WIDTH], ymap[SCREEN_HEIGHT], ymap2[SCREEN_HEIGHT];
        if (tw != w || th != h){
            tw = w; th = h;
            for (int x = 0; x < SCREEN_WIDTH; x++) xmap[x] = x * w / SCREEN_WIDTH;
            for (int y = 0; y < SCREEN_HEIGHT; y++){
                ymap[y] = y * h / SCREEN_HEIGHT;
                ymap2[y] = (h > SCREEN_HEIGHT && ymap[y] + 1 < h) ? ymap[y] + 1 : ymap[y];  // h>240 -> mixuj 2 radky
            }
        }
        int dx2 = w >= 2 * SCREEN_WIDTH;          // vodorovne aspon 2 zdrojove pixely
        for (int y = 0; y < SCREEN_HEIGHT; y++){
            const uint16_t *r0 = pixels + ymap[y] * sp;
            const uint16_t *r1 = pixels + ymap2[y] * sp;
            color_t *d = g_emu + y * SCREEN_WIDTH;
            if (dx2) for (int x = 0; x < SCREEN_WIDTH; x++){
                int sx = xmap[x];
                d[x] = avg565(avg565(r0[sx], r0[sx+1]), avg565(r1[sx], r1[sx+1]));
            }
            else for (int x = 0; x < SCREEN_WIDTH; x++) d[x] = avg565(r0[xmap[x]], r1[xmap[x]]);
        }
        g_emu_dirty = 1;
        g_perf_blit_us += now_us() - t0; g_perf_blits++;
    }
    RenderSurface surf;
};

// cas pro jadro; behem pauzy (menu) cas "stoji", aby casovace po navratu nedohanely
static uint64_t g_paused_us = 0;
class PaxTimer : public TimerInterface {
public:
    virtual uint64_t getHostFreq() override { return 1000000; }
    virtual uint64_t getTicks() override {
        struct timeval tv; gettimeofday(&tv, NULL);
        return (uint64_t)tv.tv_sec * 1000000 + tv.tv_usec - g_paused_us;
    }
};

// ---- zvuk: jadro plni 8bit unsigned buffer; my ho tahame podle volneho mista v DSP ----
static int g_dsp_fd = -1;
static int g_dsp_ospace = 0;   // 1 = funguje SNDCTL_DSP_GETOSPACE
class PaxAudio : public AudioInterface {
public:
    virtual void init(VM &vm) override {
        if (!vm.config.enableAudio) return;
        int fd = open(DSP_PATH, O_WRONLY);
        if (fd < 0) fd = open("/dev/dsp", O_WRONLY);
        if (fd < 0){ perror("[SND] open dsp"); return; }
        int fmt = AFMT_S16_LE, ch = 1, rate = SND_RATE;
        ioctl(fd, SOUND_PCM_WRITE_BITS, &fmt);
        ioctl(fd, SOUND_PCM_WRITE_CHANNELS, &ch);
        ioctl(fd, SOUND_PCM_WRITE_RATE, &rate);
        audio_buf_info bi;
        g_dsp_ospace = (ioctl(fd, SNDCTL_DSP_GETOSPACE, &bi) == 0 && bi.bytes > 0);
        printf("[SND] dsp fd=%d fmt=0x%x ch=%d rate=%d ospace=%d\n", fd, fmt, ch, rate,
               g_dsp_ospace ? bi.bytes : -1); FL();
        g_dsp_fd = fd;
    }
    virtual void shutdown() override { if (g_dsp_fd >= 0){ close(g_dsp_fd); g_dsp_fd = -1; } }
};

class PaxHost : public Faux86::HostSystemInterface {
public:
    virtual FrameBufferInterface &getFrameBuffer() override { return fb; }
    virtual TimerInterface &getTimer() override { return timer; }
    virtual AudioInterface &getAudio() override { return audio; }
    virtual DiskInterface *openFile(const char *filename) override {
        PaxDisk *d = new PaxDisk(filename);
        if (!d->isValid()){ delete d; return nullptr; }
        return d;
    }
    PaxFrameBuffer fb;
    PaxTimer timer;
    PaxAudio audio;
};

// prenos zvuku z jadra do DSP (vola se z hlavni smycky)
static void audio_pump(VM *vm){
    if (g_dsp_fd < 0) return;
    int avail = vm->audio.available();
    if (avail <= 0) return;
    int n;
    if (g_dsp_ospace){
        audio_buf_info bi;
        if (ioctl(g_dsp_fd, SNDCTL_DSP_GETOSPACE, &bi) != 0) return;
        n = bi.bytes / 2;                         // volne misto ve vzorcich (S16)
        if (n < 256) return;                      // po malych kouscich nema smysl
    } else {
        n = SND_RATE / 50;                        // bez GETOSPACE: 20 ms bloky, blokujici zapis
        if (avail < n) return;
    }
    if (n > avail) n = avail;
    if (n > 2048) n = 2048;
    static uint8_t u8[2048];
    static int16_t s16[2048];
    vm->audio.fillAudioBuffer(u8, n);
    for (int i = 0; i < n; i++){
        int v = ((int)u8[i] - 128) * 256 * g_cfg.volume / 100;
        s16[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    }
    const char *p = (const char *)s16;
    int len = n * 2;
    while (len > 0){
        int w = write(g_dsp_fd, p, len);
        if (w < 0){ if (errno == EINTR || errno == EAGAIN){ usleep(500); continue; } break; }
        if (w == 0){ usleep(500); continue; }
        len -= w; p += w;
    }
}

// ================= kresleni (font8x8) =================
static inline color_t rgb565(int r, int g, int b){
    return (color_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
static void draw_char(color_t *buf, int x, int y, char c, color_t col){
    if (c < 32 || c > 127) c = '?';
    const uint8_t *g = font8x8_basic[c - 32];
    for (int ry = 0; ry < 8; ry++)
        for (int rx = 0; rx < 8; rx++)
            if (g[ry] & (1 << rx)){
                int px = x + rx, py = y + ry;
                if (px >= 0 && px < SCREEN_WIDTH && py >= 0 && py < SCREEN_HEIGHT)
                    buf[py * SCREEN_WIDTH + px] = col;
            }
}
static void draw_text(color_t *buf, int x, int y, const char *s, color_t col){
    for (; *s; s++){ draw_char(buf, x, y, *s, col); x += 8; }
}
static void draw_bar(color_t *buf, int x, int y, int w, int h, color_t col){
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++){
        int px = x + xx, py = y + yy;
        if (px >= 0 && px < SCREEN_WIDTH && py >= 0 && py < SCREEN_HEIGHT) buf[py * SCREEN_WIDTH + px] = col;
    }
}
// ztmaveni obdelniku (pruhledne pozadi pro OSK/menu nad obrazem PC)
static void dim_rect(color_t *buf, int x, int y, int w, int h){
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++){
        int px = x + xx, py = y + yy;
        if (px >= 0 && px < SCREEN_WIDTH && py >= 0 && py < SCREEN_HEIGHT){
            color_t c = buf[py * SCREEN_WIDTH + px];
            buf[py * SCREEN_WIDTH + px] = (c >> 2) & 0x39E7;
        }
    }
}

static color_t *g_fb = NULL;
// otoceny blit do framebufferu (180° - rusi se s fyzickym drzenim PAXu)
static void present(void){
    // po 32 bitech (2 pixely), polovina zapisu do pomale pameti displeje
    uint32_t *d = (uint32_t *)g_fb;
    const uint32_t *s = (const uint32_t *)g_frame;
    const int n2 = SCREEN_WIDTH * SCREEN_HEIGHT / 2;
    for (int i = 0; i < n2; i++){
        uint32_t v = s[n2 - 1 - i];
        d[i] = (v >> 16) | (v << 16);
    }
}

#define COL_SEL  rgb565(255,255,0)
#define COL_TXT  rgb565(230,230,230)
#define COL_HELP rgb565(170,200,255)
#define COL_BLK  rgb565(0,0,0)
#define COL_KEY  rgb565(40,40,70)
#define COL_HOLD rgb565(200,60,60)

// ================= vstup z PAX klavesnice =================
// Udalosti se ctou do fronty; menu i emulace si je vybiraji pres kbd_next().
static int g_kfd = -1;
static int kbd_next(int *code, int *val){
    if (g_kfd < 0) return 0;
    struct input_event ev;
    for (;;){
        int rd = read(g_kfd, &ev, sizeof(ev));
        if (rd < (int)sizeof(ev)) return 0;
        if (ev.type != EV_KEY || ev.value < 0 || ev.value > 1) continue;  // autorepeat (2) ignorujeme
        printf("[KBD] code=%d val=%d\n", ev.code, ev.value); FL();
        *code = ev.code; *val = ev.value;
        return 1;
    }
}
// zahodi cekajici udalosti; ceka, dokud keypad 150 ms mlci (max 1 s)
static void kbd_flush(void){
    if (g_kfd < 0) return;
    struct input_event ev;
    int quiet = 0;
    for (int t = 0; t < 100 && quiet < 15; t++){
        int got = 0;
        while (read(g_kfd, &ev, sizeof(ev)) == (int)sizeof(ev)) got = 1;
        quiet = got ? 0 : quiet + 1;
        usleep(10000);
    }
}

// navigace v menu - pevne klavesy (displej otoceny: 6 nahoru, 4 dolu, 2 vlevo, 8 vpravo)
enum { MK_NONE, MK_UP, MK_DOWN, MK_LEFT, MK_RIGHT, MK_OK, MK_BACK, MK_OTHER };
static int menu_key(int code){
    switch (code){
        case 7:  return MK_UP;      // 6
        case 5:  return MK_DOWN;    // 4
        case 3:  return MK_LEFT;    // 2
        case 9:  return MK_RIGHT;   // 8
        case 6:  case SC_ENTER: return MK_OK;   // 5 / zelena
        case SC_ESC: return MK_BACK;
    }
    return MK_OTHER;
}

// ================= PC klavesnice: stisk/uvolneni s min. podrzenim a typematic =================
#define MIN_HOLD_MS   60     // kratke tuknuti se jinak ztrati (hra si nevsimne)
#define REPEAT_DELAY  500
#define REPEAT_RATE   80
static VM *g_vm = NULL;
static uint64_t g_pc_down_at[128];   // 0 = nedrzeno
static uint64_t g_pc_up_at[128];     // odlozene uvolneni (0 = zadne)
static uint64_t g_pc_rep_at[128];    // dalsi typematic opakovani
static void pc_down(uint8_t sc){
    if (!sc || sc >= 128 || !g_vm) return;
    uint64_t t = now_ms();
    g_pc_up_at[sc] = 0;
    if (g_pc_down_at[sc]) return;                 // uz drzena
    g_pc_down_at[sc] = t;
    g_pc_rep_at[sc] = t + REPEAT_DELAY;
    g_vm->input.handleKeyDown(sc);
}
static void pc_up(uint8_t sc){
    if (!sc || sc >= 128 || !g_vm || !g_pc_down_at[sc]) return;
    uint64_t t = now_ms();
    if (t - g_pc_down_at[sc] < MIN_HOLD_MS){ g_pc_up_at[sc] = g_pc_down_at[sc] + MIN_HOLD_MS; return; }
    g_pc_down_at[sc] = 0; g_pc_up_at[sc] = 0;
    g_vm->input.handleKeyUp(sc);
}
static void pc_keys_tick(void){
    uint64_t t = now_ms();
    for (int sc = 1; sc < 128; sc++){
        if (!g_pc_down_at[sc]) continue;
        if (g_pc_up_at[sc] && t >= g_pc_up_at[sc]){
            g_pc_down_at[sc] = 0; g_pc_up_at[sc] = 0;
            g_vm->input.handleKeyUp(sc);
        } else if (!g_pc_up_at[sc] && !is_modifier(sc) && t >= g_pc_rep_at[sc]){
            g_pc_rep_at[sc] = t + REPEAT_RATE;
            g_vm->input.handleKeyDown(sc);       // typematic: opakovany make
        }
    }
}
static void pc_release_all(void){
    for (int sc = 1; sc < 128; sc++)
        if (g_pc_down_at[sc]){ g_pc_down_at[sc] = 0; g_pc_up_at[sc] = 0; if (g_vm) g_vm->input.handleKeyUp(sc); }
}

// ================= klavesnice na obrazovce (OSK) =================
#define OSK_CW 26
#define OSK_CH 13
#define OSK_W  (OSK_COLS * OSK_CW)
#define OSK_H  (OSK_ROWS * OSK_CH)
static int g_osk_on = 0, g_osk_r = 2, g_osk_c = 0, g_osk_top = 0;
static uint8_t g_osk_sticky[4];      // drzene modifikatory (scankody), 0 = volno
static uint8_t g_osk_held = 0;       // klavesa drzena pres 5/Zel

static int sticky_on(uint8_t sc){ for (int i = 0; i < 4; i++) if (g_osk_sticky[i] == sc) return 1; return 0; }
static void sticky_toggle(uint8_t sc){
    for (int i = 0; i < 4; i++) if (g_osk_sticky[i] == sc){ g_osk_sticky[i] = 0; pc_up(sc); return; }
    for (int i = 0; i < 4; i++) if (!g_osk_sticky[i]){ g_osk_sticky[i] = sc; pc_down(sc); return; }
}
static void sticky_release(void){
    for (int i = 0; i < 4; i++) if (g_osk_sticky[i]){ pc_up(g_osk_sticky[i]); g_osk_sticky[i] = 0; }
}

// vykresli mrizku OSK; sel_r/sel_c = kurzor; picker = vyber klavesy pro mapovani
static void osk_draw(color_t *buf, int top, int sel_r, int sel_c, const char *title){
    int x0 = (SCREEN_WIDTH - OSK_W) / 2;
    int y0 = top ? 2 : SCREEN_HEIGHT - OSK_H - 2;
    if (title){ y0 = SCREEN_HEIGHT - OSK_H - 14; }
    dim_rect(buf, 0, y0 - 2, SCREEN_WIDTH, OSK_H + 4 + (title ? 12 : 0));
    for (int r = 0; r < OSK_ROWS; r++)
        for (int c = 0; c < OSK_COLS; c++){
            const PcKey &k = OSK[r][c];
            if (!k.sc) continue;
            int x = x0 + c * OSK_CW, y = y0 + r * OSK_CH;
            int sel = (r == sel_r && c == sel_c);
            int held = !title && (sticky_on(k.sc) || (g_osk_held == k.sc && g_osk_held));
            draw_bar(buf, x + 1, y + 1, OSK_CW - 2, OSK_CH - 2, held ? COL_HOLD : sel ? COL_SEL : COL_KEY);
            int tw = strlen(k.label) * 8;
            draw_text(buf, x + (OSK_CW - tw) / 2, y + 3, k.label, sel ? COL_BLK : COL_TXT);
        }
    if (title) draw_text(buf, 4, y0 + OSK_H + 2, title, COL_HELP);
}
// pohyb kurzoru OSK; preskakuje prazdne bunky
static void osk_move(int *r, int *c, int mk){
    for (int i = 0; i < OSK_COLS; i++){
        if (mk == MK_UP)    *r = (*r + OSK_ROWS - 1) % OSK_ROWS;
        if (mk == MK_DOWN)  *r = (*r + 1) % OSK_ROWS;
        if (mk == MK_LEFT)  *c = (*c + OSK_COLS - 1) % OSK_COLS;
        if (mk == MK_RIGHT) *c = (*c + 1) % OSK_COLS;
        if (OSK[*r][*c].sc) return;
        if (mk == MK_UP || mk == MK_DOWN) mk = MK_LEFT;   // prazdno -> uhni doleva
    }
}
// zpracuje klavesu v rezimu OSK; vraci 1 kdyz se ma OSK zavrit
static int osk_key(int code, int val){
    int mk = menu_key(code);
    if (code == SC_FUNC || code == SC_ESC){
        if (val == 1){ if (g_osk_held){ pc_up(g_osk_held); g_osk_held = 0; } return 1; }
        return 0;
    }
    if (code == SC_ALPHA){ if (val == 1) g_osk_top = !g_osk_top; return 0; }
    if (mk == MK_OK){
        uint8_t sc = OSK[g_osk_r][g_osk_c].sc;
        if (val == 1){
            if (is_modifier(sc)) sticky_toggle(sc);
            else { g_osk_held = sc; pc_down(sc); }
        } else if (g_osk_held){
            pc_up(g_osk_held); g_osk_held = 0;
            sticky_release();                          // Shift/Ctrl/Alt plati pro jednu klavesu
        }
        return 0;
    }
    if (val == 1 && mk >= MK_UP && mk <= MK_RIGHT) osk_move(&g_osk_r, &g_osk_c, mk);
    if (val == 1 && code == SC_0){ pc_down(0x39); pc_up(0x39); }    // 0 = mezernik
    if (val == 1 && code == SC_BACK){ pc_down(0x0E); pc_up(0x0E); } // < = backspace
    return 0;
}

// vyber PC klavesy (pro nastaveni mapovani). Vraci scankod, 0 = zadna, -1 = zruseno
static int osk_pick(uint8_t cur){
    int r = 2, c = 0;
    for (int rr = 0; rr < OSK_ROWS; rr++) for (int cc = 0; cc < OSK_COLS; cc++)
        if (cur && OSK[rr][cc].sc == cur){ r = rr; c = cc; }
    kbd_flush();
    for (;;){
        int code, val;
        while (kbd_next(&code, &val)){
            if (val != 1) continue;
            int mk = menu_key(code);
            if (mk == MK_BACK) return -1;
            if (mk == MK_OK) return OSK[r][c].sc;
            if (code == SC_BACK) return 0;          // < = zrusit mapovani
            if (mk >= MK_UP && mk <= MK_RIGHT) osk_move(&r, &c, mk);
        }
        memset(g_frame, 0, sizeof(g_frame));
        draw_text(g_frame, 8, 8, "VYBER PC KLAVESU", COL_SEL);
        draw_text(g_frame, 8, 24, "6/4/2/8 pohyb, 5/Zel = vybrat", COL_TXT);
        draw_text(g_frame, 8, 36, "< = nic, X = zrusit", COL_TXT);
        osk_draw(g_frame, 0, r, c, "Mapovani PAX klavesy");
        present();
        usleep(20000);
    }
}

// ================= menu =================
static void menu_bg(const char *title){
    memset(g_frame, 0, sizeof(g_frame));
    draw_bar(g_frame, 0, 0, SCREEN_WIDTH, 16, rgb565(0,0,120));
    draw_text(g_frame, 6, 4, title, COL_SEL);
}
static void menu_row(int y, int sel, const char *txt){
    if (sel){ draw_bar(g_frame, 2, y - 2, SCREEN_WIDTH - 4, 12, rgb565(60,60,0)); draw_text(g_frame, 4, y, ">", COL_SEL); }
    draw_text(g_frame, 16, y, txt, sel ? COL_SEL : COL_TXT);
}
static void menu_help(const char *l1, const char *l2){
    draw_bar(g_frame, 0, SCREEN_HEIGHT - 24, SCREEN_WIDTH, 24, rgb565(20,20,20));
    draw_text(g_frame, 4, SCREEN_HEIGHT - 22, l1, COL_HELP);
    if (l2) draw_text(g_frame, 4, SCREEN_HEIGHT - 11, l2, COL_HELP);
}

// nastaveni klaves aktualniho profilu
static void key_settings(void){
    enum { R_PROF = 0, R_FIRST = 1, R_DEFAULT = R_FIRST + NPK, R_BACK, NROWS };
    int cursor = 0;
    kbd_flush();
    for (;;){
        int code, val;
        while (kbd_next(&code, &val)){
            if (val != 1) continue;
            int mk = menu_key(code);
            if (mk == MK_BACK){ cfg_save(); kbd_flush(); return; }
            if (mk == MK_UP)   cursor = (cursor + NROWS - 1) % NROWS;
            if (mk == MK_DOWN) cursor = (cursor + 1) % NROWS;
            if (cursor == R_PROF && (mk == MK_LEFT || mk == MK_RIGHT))
                g_cfg.profile = (g_cfg.profile + (mk == MK_LEFT ? NPROF - 1 : 1)) % NPROF;
            if (mk == MK_OK){
                if (cursor >= R_FIRST && cursor < R_FIRST + NPK){
                    int sc = osk_pick(g_cfg.map[g_cfg.profile][cursor - R_FIRST]);
                    if (sc >= 0) g_cfg.map[g_cfg.profile][cursor - R_FIRST] = sc;
                    kbd_flush();
                }
                else if (cursor == R_DEFAULT) cfg_profile_default(g_cfg.profile);
                else if (cursor == R_BACK){ cfg_save(); kbd_flush(); return; }
            }
        }
        menu_bg("KLAVESY (profil)");
        char line[48];
        int y = 20;
        for (int i = 0; i < NROWS; i++){
            if (i == R_PROF) snprintf(line, sizeof(line), "Profil: < %d %s >", g_cfg.profile + 1, g_cfg.name[g_cfg.profile]);
            else if (i < R_DEFAULT){
                int k = i - R_FIRST;
                snprintf(line, sizeof(line), "PAX %-5s -> %s", PK_NAME[k], pc_key_name(g_cfg.map[g_cfg.profile][k]));
            }
            else if (i == R_DEFAULT) snprintf(line, sizeof(line), "Vychozi pro tento profil");
            else snprintf(line, sizeof(line), "Zpet (ulozit)");
            menu_row(y, i == cursor, line);
            y += 12;
        }
        menu_help("5/Zel = zmenit (vyber z PC klavesnice)", "FUNC=OSK a X=menu jsou pevne. X=zpet");
        present();
        usleep(20000);
    }
}

// Hlavni menu pred startem. Vraci 1 = start, 0 = konec.
static int main_menu(void){
    enum { R_START, R_BOOT, R_C, R_A, R_PROF, R_KEYS, R_SND, R_VOL, R_CPU, R_QUIT, NROWS };
    static int cursor = 0;
    scan_images();
    kbd_flush();
    for (;;){
        int code, val;
        while (kbd_next(&code, &val)){
            if (val != 1) continue;
            int mk = menu_key(code);
            if (mk == MK_BACK){ cfg_save(); return 0; }
            if (mk == MK_UP)   cursor = (cursor + NROWS - 1) % NROWS;
            if (mk == MK_DOWN) cursor = (cursor + 1) % NROWS;
            int lr = mk == MK_LEFT ? -1 : mk == MK_RIGHT ? 1 : 0;
            if (mk == MK_OK && !lr) lr = 1;
            if (!lr) continue;
            switch (cursor){
                case R_START: if (mk == MK_OK){ cfg_save(); return 1; } break;
                case R_BOOT:  g_cfg.boot_c = !g_cfg.boot_c; break;
                case R_C:     cycle_image(g_cfg.imgC, lr); break;
                case R_A:     cycle_image(g_cfg.imgA, lr); break;
                case R_PROF:  g_cfg.profile = (g_cfg.profile + NPROF + lr) % NPROF; break;
                case R_KEYS:  if (mk == MK_OK) key_settings(); break;
                case R_SND:   g_cfg.sound = (g_cfg.sound + 3 + lr) % 3; break;
                case R_VOL:   g_cfg.volume += lr * 10;
                              if (g_cfg.volume < 0) g_cfg.volume = 0;
                              if (g_cfg.volume > 200) g_cfg.volume = 200; break;
                case R_CPU:   g_cfg.cpu = (g_cfg.cpu + 3 + lr) % 3; break;   // 8086 / 186 / V20
                case R_QUIT:  if (mk == MK_OK){ cfg_save(); return 0; } break;
            }
        }
        menu_bg("PC XT (Faux86) " PC_VERSION);
        static const char *CPU_NAME[] = { "8086", "80186", "NEC V20" };
        char line[48];
        int y = 24;
        for (int i = 0; i < NROWS; i++){
            switch (i){
                case R_START: snprintf(line, sizeof(line), "START"); break;
                case R_BOOT:  snprintf(line, sizeof(line), "Boot z: < %s >", g_cfg.boot_c ? "C: (disk)" : "A: (disketa)"); break;
                case R_C:     snprintf(line, sizeof(line), "C: < %s >", g_cfg.imgC[0] ? g_cfg.imgC : "zadny"); break;
                case R_A:     snprintf(line, sizeof(line), "A: < %s >", g_cfg.imgA[0] ? g_cfg.imgA : "zadna"); break;
                case R_PROF:  snprintf(line, sizeof(line), "Profil klaves: < %s >", g_cfg.name[g_cfg.profile]); break;
                case R_KEYS:  snprintf(line, sizeof(line), "Nastaveni klaves..."); break;
                case R_SND:   snprintf(line, sizeof(line), "Zvuk: < %s >", SND_NAME[g_cfg.sound]); break;
                case R_VOL:   snprintf(line, sizeof(line), "Hlasitost: < %d%% >", g_cfg.volume); break;
                case R_CPU:   snprintf(line, sizeof(line), "CPU: < %s >", CPU_NAME[g_cfg.cpu]); break;
                case R_QUIT:  snprintf(line, sizeof(line), "Konec"); break;
            }
            menu_row(y, i == cursor, line);
            y += 15;
        }
        menu_help("6/4 vyber, 2/8 zmenit, 5/Zel potvrdit", "Ve hre: FUNC = klavesnice, X = menu");
        present();
        usleep(20000);
    }
}

// Menu behem emulace (cervene X). Vraci 1 = pokracovat, 0 = konec emulace.
static int pause_menu(void){
    enum { R_CONT, R_PROF, R_KEYS, R_A, R_CAD, R_VOL, R_REND, R_QUIT, NROWS };
    int cursor = 0;
    char newA[48]; strcpy(newA, g_cfg.imgA);
    pc_release_all();
    uint64_t t0 = now_ms();
    scan_images();
    kbd_flush();
    int result = -1;
    while (result < 0){
        int code, val;
        while (kbd_next(&code, &val)){
            if (val != 1) continue;
            int mk = menu_key(code);
            if (mk == MK_BACK){ result = 1; break; }
            if (mk == MK_UP)   cursor = (cursor + NROWS - 1) % NROWS;
            if (mk == MK_DOWN) cursor = (cursor + 1) % NROWS;
            int lr = mk == MK_LEFT ? -1 : mk == MK_RIGHT ? 1 : 0;
            if (cursor == R_PROF && lr) g_cfg.profile = (g_cfg.profile + NPROF + lr) % NPROF;
            if (cursor == R_REND && (lr || mk == MK_OK)){ g_pax_fast = !g_pax_fast; continue; }
            if (cursor == R_A && lr) cycle_image(newA, lr);
            if (cursor == R_VOL && lr){
                g_cfg.volume += lr * 10;
                if (g_cfg.volume < 0) g_cfg.volume = 0;
                if (g_cfg.volume > 200) g_cfg.volume = 200;
            }
            if (mk != MK_OK) continue;
            if (cursor == R_CONT) result = 1;
            if (cursor == R_KEYS) key_settings();
            if (cursor == R_A){
                // vymena diskety A: (jadro si stary disk zavre)
                strcpy(g_cfg.imgA, newA);
                char path[96]; snprintf(path, sizeof(path), DIR_APP "%s", g_cfg.imgA);
                if (g_cfg.imgA[0]) g_vm->drives.insertDisk(DRIVE_A, g_vm->config.hostSystemInterface->openFile(path));
                else g_vm->drives.ejectDisk(DRIVE_A);
                result = 1;
            }
            if (cursor == R_CAD){
                g_vm->input.handleKeyDown(0x1D); g_vm->input.handleKeyDown(0x38); g_vm->input.handleKeyDown(0x53);
                g_vm->input.handleKeyUp(0x53);   g_vm->input.handleKeyUp(0x38);   g_vm->input.handleKeyUp(0x1D);
                result = 1;
            }
            if (cursor == R_QUIT) result = 0;
        }
        memcpy(g_frame, g_emu, sizeof(g_frame));
        dim_rect(g_frame, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
        draw_bar(g_frame, 0, 0, SCREEN_WIDTH, 16, rgb565(0,0,120));
        draw_text(g_frame, 6, 4, "PAUZA", COL_SEL);
        char line[48];
        int y = 24;
        for (int i = 0; i < NROWS; i++){
            switch (i){
                case R_CONT: snprintf(line, sizeof(line), "Pokracovat"); break;
                case R_PROF: snprintf(line, sizeof(line), "Profil klaves: < %s >", g_cfg.name[g_cfg.profile]); break;
                case R_KEYS: snprintf(line, sizeof(line), "Nastaveni klaves..."); break;
                case R_A:    snprintf(line, sizeof(line), "Vymenit A: < %s >", newA[0] ? newA : "vysunout"); break;
                case R_CAD:  snprintf(line, sizeof(line), "Ctrl+Alt+Del"); break;
                case R_VOL:  snprintf(line, sizeof(line), "Hlasitost: < %d%% >", g_cfg.volume); break;
                case R_REND: snprintf(line, sizeof(line), "Vykreslovani: < %s >", g_pax_fast ? "rychle" : "puvodni"); break;
                case R_QUIT: snprintf(line, sizeof(line), "Ukoncit emulator"); break;
            }
            menu_row(y, i == cursor, line);
            y += 15;
        }
        snprintf(line, sizeof(line), "Obraz PC %dx%d", g_src_w, g_src_h);
        menu_help(line, "X = pokracovat");
        present();
        usleep(20000);
    }
    cfg_save();
    kbd_flush();
    g_paused_us += (now_ms() - t0) * 1000;   // casovace PC po dobu menu stoji
    return result;
}

#ifdef PC_HOSTTEST
// Test na PC (x86): od 8. s napise PC_HOSTTEST_CMD pres pc_down/pc_up,
// po PC_HOSTTEST s ulozi obraz (g_emu) do hosttest.ppm a skonci.
#ifndef PC_HOSTTEST_CMD
#define PC_HOSTTEST_CMD "ver\r"
#endif
static uint8_t ascii_sc(char ch){
    static const char *ROWS = "qwertyuiop\0\0\0\0asdfghjkl\0\0\0\0\0zxcvbnm";
    if (ch >= 'a' && ch <= 'z') for (int i = 0; ROWS[i] || i < 40; i++) if (ROWS[i] == ch) return 0x10 + i;
    if (ch >= '1' && ch <= '9') return 0x02 + ch - '1';
    switch (ch){ case '0': return 0x0B; case ' ': return 0x39; case '\r': return 0x1C;
                 case '\\': return 0x2B; case '.': return 0x34; case '-': return 0x0C; }
    return 0;
}
static int hosttest_tick(uint64_t t){
    static uint64_t t0 = 0; static int step = 0;
    static const char CMD[] = PC_HOSTTEST_CMD;
    if (!t0) t0 = t;
    uint64_t el = t - t0;
    int n = (int)sizeof(CMD) - 1;
    if (step < 2 * n && el > 8000 + (uint64_t)step * 150){
        uint8_t sc = ascii_sc(CMD[step / 2]);
        if (step & 1) pc_up(sc); else pc_down(sc);
        step++;
    }
    if (el < (uint64_t)PC_HOSTTEST * 1000) return 0;
    FILE *f = fopen("hosttest.ppm", "wb");
    fprintf(f, "P6 %d %d 255\n", SCREEN_WIDTH, SCREEN_HEIGHT);
    for (int i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; i++){
        color_t c = g_emu[i];
        fputc((c >> 8) & 0xF8, f); fputc((c >> 3) & 0xFC, f); fputc((c << 3) & 0xF8, f);
    }
    fclose(f);
    printf("[TEST] hosttest.ppm ulozen\n"); FL();
    return 1;
}
#endif

// ================= emulace =================
static void run_pc(void){
    PaxHost *host = new PaxHost();
    Config *cfg = new Config(host);

    cfg->loadBiosRom(BIOS_PATH);
    cfg->loadVideoRom(VROM_PATH);
    cfg->loadCharRom(CHAR_PATH);
    cfg->loadBootRom(BASIC_PATH);
    char path[96];
    if (g_cfg.imgA[0]){ snprintf(path, sizeof(path), DIR_APP "%s", g_cfg.imgA); cfg->loadFD0(path); }
    if (g_cfg.imgC[0]){ snprintf(path, sizeof(path), DIR_APP "%s", g_cfg.imgC); cfg->loadHD0(path); }
    cfg->bootDrive = g_cfg.boot_c ? 128 : 0;
    if (g_cfg.boot_c && !cfg->diskDriveC) cfg->bootDrive = 0;
    if (!g_cfg.boot_c && !cfg->diskDriveA) cfg->bootDrive = cfg->diskDriveC ? 128 : 255;

    cfg->cpuType = g_cfg.cpu;
    cfg->cpuSpeed = 100;                // exec86(100*100) = 10000 instrukci na simulate(); bez brzdy,
                                        // jen kratsi kousky -> vstup a zvuk se obsluhuji casteji
    cfg->frameDelay = 40;               // 25 snimku/s staci a setri CPU
    cfg->cpuTiming = 127;               // casovace kazdych 128 instrukci (gettimeofday je na PAXu drahy)
    cfg->singleThreaded = true;
    cfg->enableAudio = g_cfg.sound != SND_OFF;
    cfg->usePCSpeaker = true;
    cfg->useAdlib = g_cfg.sound == SND_ADLIB;
    cfg->useOPL3 = false;               // lehci OPL2
    cfg->useSoundBlaster = false;
    cfg->useDisneySoundSource = false;
    cfg->audio.sampleRate = SND_RATE;
    cfg->audio.latency = 100;
    cfg->monitorDisplay = MONITOR_DISPLAY_COLOR;
    cfg->framebuffer.width = VIDEO_FRAMEBUFFER_WIDTH;
    cfg->framebuffer.height = VIDEO_FRAMEBUFFER_HEIGHT;

    printf("[PC] VM: %u B, boot=0x%02x\n", (unsigned)sizeof(VM), cfg->bootDrive); FL();
    VM *vm = new VM(*cfg);
    if (!vm || !vm->init()){
        printf("[PC] CHYBA: init VM (chybi pc_bios.bin / pc_video.bin / pc_ascii.dat?)\n"); FL();
        menu_bg("CHYBA");
        draw_text(g_frame, 8, 30, "Chybi ROM soubory v MAINAPP:", COL_TXT);
        draw_text(g_frame, 8, 46, "pc_bios.bin pc_video.bin", COL_TXT);
        draw_text(g_frame, 8, 58, "pc_ascii.dat", COL_TXT);
        draw_text(g_frame, 8, 80, "X = zpet", COL_HELP);
        present();
        kbd_flush();
        for (;;){ int c, v; if (kbd_next(&c, &v) && v == 1 && c == SC_ESC) break; usleep(20000); }
        kbd_flush();
        delete vm;
        return;
    }
    host->init(vm);
    g_vm = vm;
    memset(g_pc_down_at, 0, sizeof(g_pc_down_at));
    memset(g_pc_up_at, 0, sizeof(g_pc_up_at));
    int8_t pk_active[NPK]; memset(pk_active, 0, sizeof(pk_active));
    uint8_t pk_sc[NPK]; memset(pk_sc, 0, sizeof(pk_sc));
    g_osk_on = 0; g_osk_held = 0; memset(g_osk_sticky, 0, sizeof(g_osk_sticky));
    kbd_flush();

    // jak drahy je gettimeofday (jadro ho vola kazdych cpuTiming+1 instrukci)
    {
        uint64_t a = now_us();
        for (int i = 0; i < 1000; i++) now_us();
        printf("[PERF] gettimeofday: %llu ns/volani\n", (unsigned long long)(now_us() - a)); FL();
    }
    uint64_t last_poll = 0, frames = 0, sims = 0, stat_t = now_ms();
    uint64_t p_sim = 0, p_snd = 0, p_ui = 0;
    int running = 1;
    while (running){
        uint64_t q0 = now_us();
        if (!vm->simulate()) break;
        uint64_t q1 = now_us();
        sims++;
        audio_pump(vm);
        uint64_t q2 = now_us();
        p_sim += q1 - q0; p_snd += q2 - q1;

        uint64_t t = now_ms();
        if (t - last_poll < 5) continue;      // vstup a obraz staci kazdych 5 ms
        last_poll = t;

        int code, val;
        while (kbd_next(&code, &val)){
            if (g_osk_on){
                if (osk_key(code, val)){ g_osk_on = 0; sticky_release(); }
                continue;
            }
            if (code == SC_ESC){ if (val == 1){ if (!pause_menu()) running = 0; } continue; }
            if (code == SC_FUNC){
                if (val == 1){
                    for (int i = 0; i < NPK; i++) if (pk_active[i]){ pc_up(pk_sc[i]); pk_active[i] = 0; }
                    g_osk_on = 1;
                }
                continue;
            }
            int k = pk_index(code);
            if (k < 0) continue;
            if (val == 1){
                pk_sc[k] = g_cfg.map[g_cfg.profile][k];
                pk_active[k] = 1;
                pc_down(pk_sc[k]);
            } else if (pk_active[k]){
                pk_active[k] = 0;
                pc_up(pk_sc[k]);
            }
        }
        pc_keys_tick();
#ifdef PC_HOSTTEST
        if (hosttest_tick(t)) running = 0;
#endif

        if (g_emu_dirty || g_osk_on){
            g_emu_dirty = 0;
            memcpy(g_frame, g_emu, sizeof(g_frame));
            if (g_osk_on) osk_draw(g_frame, g_osk_top, g_osk_r, g_osk_c, NULL);
            present();
            frames++;
        }
        p_ui += now_us() - q2;
        if (t - stat_t >= 5000){
            printf("[PC] %llu snimku, %llu sim/5s, obraz %dx%d\n", (unsigned long long)frames,
                   (unsigned long long)sims, g_src_w, g_src_h);
            printf("[PERF] ms/5s: simulate=%llu (z toho render %llu, %llu blitu za %llu) zvuk=%llu ui=%llu\n",
                   (unsigned long long)(p_sim / 1000), (unsigned long long)(g_perf_render_us / 1000), (unsigned long long)g_perf_blits,
                   (unsigned long long)(g_perf_blit_us / 1000), (unsigned long long)(p_snd / 1000),
                   (unsigned long long)(p_ui / 1000)); FL();
            frames = sims = 0; stat_t = t;
            p_sim = p_snd = p_ui = 0; g_perf_blits = g_perf_blit_us = g_perf_render_us = 0;
        }
    }

    pc_release_all();
    g_vm = NULL;
    printf("[PC] konec emulace\n"); FL();
    delete vm;           // ~Audio zavre DSP pres PaxAudio::shutdown, ~DriveManager disky
    if (g_dsp_fd >= 0){ close(g_dsp_fd); g_dsp_fd = -1; }
}

extern "C" void _init(void){
    printf("\n===== PAX PC XT (Faux86-remake) %s =====\n", PC_VERSION); FL();

    int fb_fd = open(FB_PATH, O_RDWR);
    if (fb_fd < 0){ perror("[FB] open"); return; }
    size_t fbsz = (size_t)SCREEN_WIDTH * SCREEN_HEIGHT * 2;
    g_fb = (color_t *)mmap(0, fbsz, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (g_fb == MAP_FAILED){ perror("[FB] mmap"); close(fb_fd); return; }

    g_kfd = open(KEYPAD_PATH, O_RDWR | O_NONBLOCK);
    printf("[KBD] %s\n", g_kfd >= 0 ? "OK" : "nedostupne"); FL();

    cfg_load();
#ifdef PC_HOSTTEST
    run_pc();
#else
    while (main_menu()) run_pc();      // po ukonceni emulace zpet do menu
#endif

    if (g_kfd >= 0) close(g_kfd);
    munmap(g_fb, fbsz);
    close(fb_fd);
    printf("========================================\n"); FL();
}

int main(void){ _init(); return 0; }
