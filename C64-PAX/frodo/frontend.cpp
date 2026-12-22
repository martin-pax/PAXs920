// frontend.cpp - PAX vstup (_init) pro Frodo Lite. Nahrazuje main.cpp.
// Menu (jako genesis/pc386): vyber hry z /data/app/MAINAPP/c64/ keypadem,
// na vyber se hra autostartne; po ukonceni (cerveny X) zpet do menu.
#include "sysdeps.h"
#include "main.h"
#include "C64.h"
#include "Prefs.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <linux/input.h>
#include "../font8x8_basic.h"   // 8x8 ASCII font (AI/)

Frodo *TheApp = nullptr;      // definovano normalne v main.cpp (nahrazujeme)
C64   *TheC64 = nullptr;

// --- podpora pro -nostartfiles (jako genesis/pc .so) ---
#ifndef FRODO_HOSTTEST
#include <link.h>
#include <elf.h>
extern "C" { void *__dso_handle = nullptr; }
// _DYNAMIC deklaruje <link.h>. Loader na PAXu vola _init (DT_INIT) a NESPUSTI
// .init_array; binutils navic pro .so neposkytuje __init_array_start/end. Najdeme
// .init_array pres DT_INIT_ARRAY v _DYNAMIC + load bias z dl_iterate_phdr.
static ElfW(Addr) s_bias = 0; static int s_have_bias = 0;
static int frodo_phdr_cb(struct dl_phdr_info *info, size_t, void *){
    ElfW(Addr) dynrt = (ElfW(Addr))_DYNAMIC;
    for (int i = 0; i < info->dlpi_phnum; i++){
        const ElfW(Phdr) *p = &info->dlpi_phdr[i];
        ElfW(Addr) s = info->dlpi_addr + p->p_vaddr, e = s + p->p_memsz;
        if (dynrt >= s && dynrt < e){ s_bias = info->dlpi_addr; s_have_bias = 1; return 1; }
    }
    return 0;
}
static void run_global_ctors(void){
    dl_iterate_phdr(frodo_phdr_cb, 0);
    ElfW(Addr) arr = 0; ElfW(Xword) sz = 0;
    for (ElfW(Dyn) *d = _DYNAMIC; d->d_tag != DT_NULL; ++d){
        if (d->d_tag == DT_INIT_ARRAY)        arr = d->d_un.d_ptr;
        else if (d->d_tag == DT_INIT_ARRAYSZ) sz  = d->d_un.d_val;
    }
    if (!arr || !sz) return;
    if (s_have_bias && arr < s_bias) arr += s_bias;
    void (**fns)(void) = (void (**)(void))arr;
    for (ElfW(Xword) i = 0; i < sz / sizeof(void*); ++i) if (fns[i]) fns[i]();
}
#endif

bool Frodo::RunPrefsEditor() { return false; }

// rezim klavesnice (definovano v Display.cpp): 0=PSANI(buffer), 1=HRA(matice)
extern int g_c64_kbd_matrix;

// ROOT patch vstupu (nápad uživatele): USB klavesnice/mys maji nody
// crw------- root root -> MAINAPP je necte (evdev). Pri startu je pres loki
// (su/loader) jako root chmodneme na 666, aby je emulator cetl (down/up matice,
// mys). Kdyz zarizeni neni patchovane / klavesnice neni -> nic se nestane, jede keypad.
#ifndef FRODO_HOSTTEST
static void root_input_patch(void){
    const char *SU_LOADER = "/data/app/MAINAPP/su/loader";
    const char *SU_DIR    = "/data/app/MAINAPP/su";
    const char *SCR       = "/data/app/MAINAPP/fixinput.sh";
    if (access(SU_LOADER, F_OK) != 0){ printf("[FRODO] root patch: su/loader chybi (nepatchovano), jedu bez nej\n"); fflush(stdout); return; }
    static const char *S =
        "#!/data/app/MAINAPP/bin/sh\n"
        "chmod 666 /dev/input/event* 2>/dev/null\n";
    int fd = open(SCR, O_WRONLY|O_CREAT|O_TRUNC, 0755);
    if (fd < 0){ printf("[FRODO] root patch: nelze zapsat %s\n", SCR); fflush(stdout); return; }
    write(fd, S, strlen(S)); close(fd); chmod(SCR, 0755);
    pid_t pid = fork();
    if (pid < 0){ printf("[FRODO] root patch: fork selhal\n"); fflush(stdout); return; }
    if (pid == 0){
        setsid(); for (int f=3; f<256; f++) close(f);
        setenv("ROOTSHELL", SCR, 1);
        chdir(SU_DIR);
        execl(SU_LOADER, "loader", (char*)0);
        _exit(127);
    }
    int st; for (int i=0;i<20;i++){ if (waitpid(pid,&st,WNOHANG)==pid) break; usleep(100000); }
    printf("[FRODO] root patch vstupu aplikovan (/dev/input/event* -> 666)\n"); fflush(stdout);
}
#endif

// ===================== MENU (fb 320x240 RGB565 + keypad) =====================
#define MW 320
#define MH 240
#define MENU_DIR "/data/app/MAINAPP/c64/"
// scankody PAX keypadu
#define SC_2 3
#define SC_4 5
#define SC_6 7
#define SC_8 9
#define SC_ENTER 28
#define SC_ESC 223

static uint16_t g_mbuf[MW*MH];
static inline uint16_t mrgb(int r,int g,int b){ return (uint16_t)(((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3)); }

static void mchar(int x,int y,char c,uint16_t col){
    if (c < 32 || c > 127) c = '?';
    const uint8_t *g = font8x8_basic[(int)c-32];
    for (int ry=0; ry<8; ry++) for (int rx=0; rx<8; rx++)
        if (g[ry] & (1<<rx)){ int px=x+rx, py=y+ry;
            if (px>=0&&px<MW&&py>=0&&py<MH) g_mbuf[py*MW+px]=col; }
}
static void mtext(int x,int y,const char*s,uint16_t col){ for(;*s;s++){ mchar(x,y,*s,col); x+=8; } }
static void mpresent(uint16_t *fb){ for(int i=0;i<MW*MH;i++) fb[i]=g_mbuf[MW*MH-1-i]; } // 180°

// ===================== SD karta (jako GBAdev/gba.c, csretro) =====================
#define SD_DIR   "/mnt/sdcard"
#define SD_C64   SD_DIR "/C64"
#define PAX_DIR  "/data/app/MAINAPP/c64"
#ifndef FRODO_HOSTTEST
// OsMount z /usr/lib/libosal.so; dlopen/dlsym NEimportujeme (loader by .so nenacetl),
// adresy najdeme za behu v uz nactene libdl (dl_iterate_phdr + DT_HASH/SYMTAB/STRTAB).
struct dlfind { const char *lib, *sym; void *addr; };
static int dlfind_cb(struct dl_phdr_info *info, size_t, void *arg){
    struct dlfind *q = (struct dlfind*)arg;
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
#endif
static int sd_mounted(void){
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return 0;
    char line[256]; int r = 0;
    while (!r && fgets(line, sizeof(line), f)) r = strstr(line, " " SD_DIR " ") != NULL;
    fclose(f);
    return r;
}
static void sd_mount(void){
#ifndef FRODO_HOSTTEST
    if (!sd_mounted()){
        mkdir(SD_DIR, 0777);
        void *(*p_dlopen)(const char*, int) = (void *(*)(const char*, int))dl_find("libdl", "dlopen");
        void *(*p_dlsym)(void*, const char*) = (void *(*)(void*, const char*))dl_find("libdl", "dlsym");
        if (!p_dlopen || !p_dlsym){ printf("[SD] libdl nenalezena\n"); fflush(stdout); return; }
        void *h = p_dlopen("/usr/lib/libosal.so", 1 /* RTLD_LAZY */);
        int (*os_mount)(const char*, const char*, const char*, unsigned long, const void*) =
            h ? (int (*)(const char*, const char*, const char*, unsigned long, const void*))p_dlsym(h, "OsMount") : NULL;
        if (!os_mount){ printf("[SD] OsMount nenalezen\n"); fflush(stdout); return; }
        const char *dev = access("/dev/block/mmcblk0p1", F_OK) == 0 ? "/dev/block/mmcblk0p1" : "/dev/block/mmcblk0";
        int r = os_mount(dev, SD_DIR, "vfat", 0, NULL);
        printf("[SD] OsMount %s -> %d\n", dev, r); fflush(stdout);
    }
#endif
    if (!sd_mounted()){ printf("[SD] karta nepripojena\n"); fflush(stdout); return; }
    mkdir(SD_C64, 0777);
    printf("[SD] karta v %s, hry v %s\n", SD_DIR, SD_C64); fflush(stdout);
}

// ===================== seznam: slozky + hry =====================
// typ: 0 = BASIC (bez hry), 1 = slozka, 2 = hra, 3 = zastupce (plna cesta v name)
#define MAXG 512
struct gent { char name[96]; char type; };
static struct gent g_ent[MAXG];
static int  g_ng = 0;
static char g_dir[256] = PAX_DIR;

static int ends_with(const char*s,const char*suf){
    int ls=strlen(s), lf=strlen(suf);
    if (ls<lf) return 0;
    for(int i=0;i<lf;i++){ char a=s[ls-lf+i], b=suf[i];
        if(a>='A'&&a<='Z')a+=32; if(b>='A'&&b<='Z')b+=32; if(a!=b)return 0; }
    return 1;
}
static int is_game(const char *n){ return ends_with(n,".prg")||ends_with(n,".d64")||ends_with(n,".t64")||ends_with(n,".tap"); }
static int is_dir(const char *path){ DIR *d = opendir(path); if (!d) return 0; closedir(d); return 1; }   // bez stat()
static int gent_cmp(const void *a, const void *b){
    const struct gent *x = (const struct gent*)a, *y = (const struct gent*)b;
    if (x->type != y->type) return x->type - y->type;          // slozky pred hrami
    return strcasecmp(x->name, y->name);
}
static void add_ent(const char *n, int type){
    if (g_ng >= MAXG) return;
    snprintf(g_ent[g_ng].name, sizeof(g_ent[0].name), "%s", n); g_ent[g_ng].type = type; g_ng++;
}
static void scan_games(void){
    g_ng = 0;
    int in_pax = !strcmp(g_dir, PAX_DIR), in_sd = !strncmp(g_dir, SD_DIR, strlen(SD_DIR));
    add_ent("BASIC (bez hry)", 0);
    if (strcmp(g_dir, "/")) add_ent("..", 1);
    if (in_pax && sd_mounted()) add_ent(SD_C64, 3);               // [SD karta]
    else if (in_sd) add_ent(PAX_DIR, 3);                          // [PAXfs]
    int first = g_ng;
    DIR *d = opendir(g_dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && g_ng < MAXG){
        const char *n = e->d_name;
        if (n[0] == '.' || strlen(n) >= sizeof(g_ent[0].name)) continue;
        char path[384]; snprintf(path, sizeof(path), "%s/%s", strcmp(g_dir, "/") ? g_dir : "", n);
        if (is_game(n)) add_ent(n, 2);
        else if (is_dir(path)) add_ent(n, 1);
    }
    closedir(d);
    qsort(g_ent + first, g_ng - first, sizeof(g_ent[0]), gent_cmp);
}
static void full_path(int i, char *out, size_t osz){
    if (g_ent[i].type == 3) snprintf(out, osz, "%s", g_ent[i].name);
    else snprintf(out, osz, "%s/%s", strcmp(g_dir, "/") ? g_dir : "", g_ent[i].name);
}

// vybere hru: vraci 1 a cestu v 'out' (prazdna = cisty BASIC), -1 = konec (cerveny X)
static int selector(uint16_t *fb, int kfd, int *cursor_io, char *out, size_t osz){
    int cursor = *cursor_io, top = 0;
    const int ROWS = (MH - 26 - 40) / 11;
    for(;;){
        int NROWS = g_ng + 1;              // posledni radek = prepinac klavesnice
        if (cursor >= NROWS) cursor = 0;
        struct input_event ev; int up=0,down=0,pgup=0,pgdn=0,sel=0,quit=0;
        if (kfd>=0) while (read(kfd,&ev,sizeof(ev))==(int)sizeof(ev)){
            if (ev.type!=EV_KEY||ev.value!=1) continue;
            if (ev.code==SC_6) up=1;
            else if (ev.code==SC_4) down=1;
            else if (ev.code==SC_2) pgup=1;
            else if (ev.code==SC_8) pgdn=1;
            else if (ev.code==SC_ENTER) sel=1;
            else if (ev.code==SC_ESC) quit=1;
        }
        if (quit) return -1;
        if (up)   cursor = (cursor+NROWS-1)%NROWS;
        if (down) cursor = (cursor+1)%NROWS;
        if (pgup){ cursor -= ROWS; if (cursor < 0) cursor = 0; }
        if (pgdn){ cursor += ROWS; if (cursor >= NROWS) cursor = NROWS - 1; }
        if (sel){
            if (cursor == g_ng){ g_c64_kbd_matrix = !g_c64_kbd_matrix; }          // prepinac
            else if (g_ent[cursor].type == 0){ out[0] = 0; *cursor_io = cursor; return 1; }
            else if (g_ent[cursor].type == 2){ full_path(cursor, out, osz); *cursor_io = cursor; return 1; }
            else {                                                                // slozka / zastupce / ..
                char from[96] = "", nd[256];
                if (!strcmp(g_ent[cursor].name, "..")){
                    char *sl = strrchr(g_dir, '/');
                    snprintf(from, sizeof(from), "%s", sl ? sl + 1 : "");
                    snprintf(nd, sizeof(nd), "%s", g_dir);
                    sl = strrchr(nd, '/'); if (sl == nd) nd[1] = 0; else if (sl) *sl = 0;
                } else full_path(cursor, nd, sizeof(nd));
                if (is_dir(nd)){
                    snprintf(g_dir, sizeof(g_dir), "%s", nd);
                    scan_games(); cursor = 0; top = 0;
                    for (int i = 0; from[0] && i < g_ng; i++) if (!strcmp(g_ent[i].name, from)){ cursor = i; break; }
                }
            }
        }
        if (cursor < g_ng){ if (cursor < top) top = cursor; if (cursor >= top + ROWS) top = cursor - ROWS + 1; }

        // kresli
        for(int i=0;i<MW*MH;i++) g_mbuf[i]=mrgb(0,0,40);
        for(int x=0;x<MW;x++) for (int yy=0; yy<12; yy++) g_mbuf[yy*MW+x]=mrgb(60,60,160);
        { char t[44]; snprintf(t, sizeof(t), "C64 %s", g_dir); t[39] = 0; mtext(4,2,t,mrgb(255,255,0)); }
        int y=18;
        for(int i=top;i<g_ng && i<top+ROWS;i++){
            uint16_t c = (i==cursor)? mrgb(255,255,0) : g_ent[i].type==1||g_ent[i].type==3 ? mrgb(120,200,255) : mrgb(220,220,220);
            char ln[48];
            if (g_ent[i].type == 3) snprintf(ln, sizeof(ln), "%s", strncmp(g_ent[i].name, SD_DIR, strlen(SD_DIR)) ? "[PAXfs]" : "[SD karta]");
            else if (g_ent[i].type == 1) snprintf(ln, sizeof(ln), "[%.36s]", g_ent[i].name);
            else snprintf(ln, sizeof(ln), "%.37s", g_ent[i].name);
            if (i==cursor) mtext(4,y,">",c);
            mtext(16,y,ln,c);
            y+=11;
        }
        // radek prepinace klavesnice
        { char ln[48]; snprintf(ln,sizeof(ln),"Klavesnice: %s", g_c64_kbd_matrix?"HRA (matice)":"PSANI (buffer)");
          uint16_t c=(cursor==g_ng)?mrgb(0,255,255):mrgb(160,220,220);
          if(cursor==g_ng) mtext(4,MH-34,">",c);
          mtext(16,MH-34,ln,c); }
        mtext(4,MH-22,"6/4 posun 2/8 stranka Zel=vyber",mrgb(170,170,170));
        mtext(4,MH-12,"X=konec. Ve hre X=zpet",mrgb(170,170,170));
        mpresent(fb);
        usleep(30000);
    }
}

// otevre fb pro menu (mimo Display) + keypad
static uint16_t* menu_fb_open(int *fb_fd_io){
    int fd = open("/dev/fb", O_RDWR);
    *fb_fd_io = fd;
    if (fd<0) return nullptr;
    uint16_t *p=(uint16_t*)mmap(0,(size_t)MW*MH*2,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    return (p==MAP_FAILED)?nullptr:p;
}

extern "C" void _init(void)
{
#ifndef FRODO_HOSTTEST
    run_global_ctors();
#endif
    printf("\n===== PAX C64 FRODO LITE =====\n"); fflush(stdout);
#ifndef FRODO_HOSTTEST
    root_input_patch();   // zpristupni USB klavesnici/mys pro evdev (kdyz je a jsme patchovani)
#endif

    ThePrefs.Emul1541Proc = false;
    ThePrefs.Joystick1Port = 0;
    ThePrefs.Joystick2Port = 0;

    TheApp = new Frodo();

#ifdef FRODO_HOSTTEST
    // host: bez menu, rovnou bootni (pripadne hra z makra nize)
#ifdef FRODO_HOSTTEST_PRG
    ThePrefs.LoadProgram = FRODO_HOSTTEST_PRG; ThePrefs.AutoStart = true;
#elif defined(FRODO_HOSTTEST_DISK)
    ThePrefs.DrivePath[0] = FRODO_HOSTTEST_DISK; ThePrefs.AutoStart = true;
#elif defined(FRODO_HOSTTEST_TAPE)
    ThePrefs.TapePath = FRODO_HOSTTEST_TAPE; ThePrefs.AutoStart = true;
#else
    ThePrefs.AutoStart = false;
#endif
    TheC64 = new C64; TheC64->Run(); delete TheC64; TheC64 = nullptr;
#else
    sd_mount();
    scan_games();
    int fb_fd=-1; uint16_t *fb = menu_fb_open(&fb_fd);
    int kfd = open("/dev/keypad", O_RDONLY | O_NONBLOCK);
    printf("[FRODO] menu: %d polozek, fb=%s kbd=%s\n", g_ng, fb?"ok":"NE", kfd>=0?"ok":"ne"); fflush(stdout);
    int cursor = 0;
    for(;;){
        static char path[384];
        int sel = 1; path[0] = 0;
        if (fb) sel = selector(fb, kfd, &cursor, path, sizeof(path));   // bez fb spust rovnou BASIC
        if (sel < 0){ printf("[FRODO] konec menu\n"); fflush(stdout); break; }
        // nastav autostart dle pripony
        ThePrefs.LoadProgram = ""; ThePrefs.DrivePath[0] = ""; ThePrefs.TapePath = ""; ThePrefs.AutoStart = false;
        if (path[0]){
            if (ends_with(path,".prg"))      { ThePrefs.LoadProgram = path; ThePrefs.AutoStart = true; }
            else if (ends_with(path,".tap")) { ThePrefs.TapePath    = path; ThePrefs.AutoStart = true; }
            else                             { ThePrefs.DrivePath[0]= path; ThePrefs.AutoStart = true; }
            printf("[FRODO] spoustim: %s\n", path); fflush(stdout);
        } else printf("[FRODO] cisty BASIC\n");
        // uvolni fb/keypad menu, at je prevezme Display
        if (fb){ munmap(fb,(size_t)MW*MH*2); } if (fb_fd>=0) close(fb_fd);
        if (kfd>=0) close(kfd);

        TheC64 = new C64; TheC64->Run(); delete TheC64; TheC64 = nullptr;

        if (!fb) break;   // bez fb nema smysl se vracet do menu
        fb = menu_fb_open(&fb_fd);
        kfd = open("/dev/keypad", O_RDONLY | O_NONBLOCK);
    }
    if (fb){ munmap(fb,(size_t)MW*MH*2);} if (fb_fd>=0) close(fb_fd); if (kfd>=0) close(kfd);
#endif
    printf("[FRODO] konec\n"); fflush(stdout);
}

int main(void){ _init(); return 0; }
