// frontend.cpp - PAX vstup (_init) pro Frodo Lite. Nahrazuje main.cpp.
// Menu (jako genesis/pc386): vyber hry z /data/app/MAINAPP/c64/ keypadem,
// na vyber se hra autostartne; po ukonceni (cerveny X) zpet do menu.
#include "sysdeps.h"
#include "main.h"
#include "C64.h"
#include "Prefs.h"
#include <stdio.h>
#include <string.h>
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

// seznam her
#define MAXG 24
static char g_names[MAXG][40];
static char g_paths[MAXG][128];
static int  g_ng = 0;

static int ends_with(const char*s,const char*suf){
    int ls=strlen(s), lf=strlen(suf);
    if (ls<lf) return 0;
    for(int i=0;i<lf;i++){ char a=s[ls-lf+i], b=suf[i];
        if(a>='A'&&a<='Z')a+=32; if(b>='A'&&b<='Z')b+=32; if(a!=b)return 0; }
    return 1;
}
static void scan_games(void){
    g_ng = 0;
    // prvni polozka = holy C64 (bez hry)
    strcpy(g_names[g_ng], "BASIC (bez hry)"); g_paths[g_ng][0]=0; g_ng++;
    DIR *d = opendir(MENU_DIR);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && g_ng < MAXG){
        const char*n = e->d_name;
        if (!(ends_with(n,".prg")||ends_with(n,".d64")||ends_with(n,".t64")||ends_with(n,".tap"))) continue;
        snprintf(g_paths[g_ng], 128, "%s%s", MENU_DIR, n);
        snprintf(g_names[g_ng], 40, "%s", n);
        g_ng++;
    }
    closedir(d);
}

// vraci index vybrane polozky, -1 = konec (cerveny X)
static int selector(uint16_t *fb, int kfd, int *cursor_io){
    int NROWS = g_ng + 1;              // posledni radek = prepinac klavesnice
    int cursor = *cursor_io; if (cursor>=NROWS) cursor=0;
    for(;;){
        struct input_event ev; int up=0,down=0,sel=0,quit=0;
        if (kfd>=0) while (read(kfd,&ev,sizeof(ev))==(int)sizeof(ev)){
            if (ev.type!=EV_KEY||ev.value!=1) continue;
            if (ev.code==SC_6) up=1;
            else if (ev.code==SC_4) down=1;
            else if (ev.code==SC_ENTER) sel=1;
            else if (ev.code==SC_ESC) quit=1;
        }
        if (quit) return -1;
        if (up)   cursor = (cursor+NROWS-1)%NROWS;
        if (down) cursor = (cursor+1)%NROWS;
        if (sel){
            if (cursor == g_ng){ g_c64_kbd_matrix = !g_c64_kbd_matrix; }  // prepinac
            else { *cursor_io=cursor; return cursor; }                    // hra
        }

        // kresli
        for(int i=0;i<MW*MH;i++) g_mbuf[i]=mrgb(0,0,40);
        for(int x=0;x<MW;x++){ g_mbuf[x]=mrgb(60,60,160); g_mbuf[MW+x]=mrgb(60,60,160);}
        mtext(8,4,"C64 - FRODO LITE",mrgb(255,255,0));
        int y=26;
        for(int i=0;i<g_ng;i++){
            uint16_t c = (i==cursor)? mrgb(255,255,0):mrgb(220,220,220);
            if (i==cursor) mtext(4,y,">",c);
            mtext(20,y,g_names[i],c);
            y+=11; if (y>MH-38) break;
        }
        // radek prepinace klavesnice
        { char ln[48]; snprintf(ln,sizeof(ln),"Klavesnice: %s", g_c64_kbd_matrix?"HRA (matice)":"PSANI (buffer)");
          uint16_t c=(cursor==g_ng)?mrgb(0,255,255):mrgb(160,220,220);
          if(cursor==g_ng) mtext(4,MH-34,">",c);
          mtext(20,MH-34,ln,c); }
        mtext(4,MH-22,"6=nahoru 4=dolu Zel=vyber/prepni",mrgb(170,170,170));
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
    scan_games();
    int fb_fd=-1; uint16_t *fb = menu_fb_open(&fb_fd);
    int kfd = open("/dev/keypad", O_RDONLY | O_NONBLOCK);
    printf("[FRODO] menu: %d polozek, fb=%s kbd=%s\n", g_ng, fb?"ok":"NE", kfd>=0?"ok":"ne"); fflush(stdout);
    int cursor = 0;
    for(;;){
        int sel = fb ? selector(fb, kfd, &cursor) : 0;   // bez fb spust rovnou BASIC
        if (sel < 0){ printf("[FRODO] konec menu\n"); fflush(stdout); break; }
        // nastav autostart dle pripony
        const char *path = g_paths[sel];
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
