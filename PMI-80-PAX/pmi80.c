// pmi80.c - Tesla PMI-80 emulator pro PAX S920 (nova, rychla verze)
// -----------------------------------------------------------------------------
// * 8080 (jadro z80emu.c) + monitor ROM + programy (megaROM2.h)
// * displej: segmenty se jen ukladaji do pole g_seg[9], cely obraz se kresli
//   z back-bufferu ~50x/s (stara verze kreslila do fb pri kazdem OUT = pomale)
// * ovladani DOTYKEM (/dev/tp): klavesnice 5x5 jako na originalu; i /dev/keypad
// * vzhled predrenderovany v pmi_skin.h (gen_pmi.py); prepinatelne skiny:
//   24bit BMP 240x320 v /data/app/MAINAPP/pmi80/skins a /mnt/sdcard/pmi80
//   -> klepnuti na horni listu (TESLA PMI-80) cykluje skiny
// Build: ./runPMI80.sh  (arm-none-eabi-gcc -nostartfiles -static), slot lib/PMI80.so
// -----------------------------------------------------------------------------
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <dirent.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <ctype.h>

#include "z80emu.h"
#include "z80emu.c"
#include "PMI80_rom.h"
#include "megaROM2.h"
#include "pmi_skin.h"
#include "font8x8_basic.h"
#include "pmi_progs.h"

// ============================ pamet + 8080 ================================
unsigned char *memory;                 // 64 KB (ROM 0..0x3FF, program 0x400, RAM jinde)
static Z80_STATE g_state;
static unsigned char LEDcontrol = 0;   // vybrana pozice displeje / sloupec klavesnice
static unsigned char g_seg[9];         // posledni zapsana hodnota (ladeni)
static unsigned char g_acc[9];         // akumulace rozsvicenych segmentu za snimek (dosvit multiplexu)

void z80lowmemwrite(int addr, int val){ (void)addr; (void)val; }   // zapis pod 0x400 = ROM, ignoruj

// ============================ klavesnice (matice) ========================
// Pro kazde vizualni tlacitko (radek,sloupec) = sloupec matice (LEDcontrol 0x07..0x0f)
// + bit v radku (0x10/0x20/0x40, aktivni v nule). RE/I jsou specialni (reset/preruseni).
enum { KT_MATRIX, KT_RESET, KT_INT };
typedef struct { unsigned char col, bit, type; } keymap_t;
static const keymap_t KEYMAP[5][5] = {
 {{0,0,KT_RESET},{0,0,KT_INT},{0x0c,0x40,KT_MATRIX},{0x0c,0x20,KT_MATRIX},{0x0b,0x10,KT_MATRIX}}, // RE I EX R BR
 {{0x0a,0x40,KT_MATRIX},{0x0b,0x40,KT_MATRIX},{0x0a,0x20,KT_MATRIX},{0x0b,0x20,KT_MATRIX},{0x0a,0x10,KT_MATRIX}}, // C D E F M
 {{0x0d,0x40,KT_MATRIX},{0x09,0x40,KT_MATRIX},{0x0d,0x20,KT_MATRIX},{0x09,0x20,KT_MATRIX},{0x0d,0x10,KT_MATRIX}}, // 8 9 A B L
 {{0x0e,0x40,KT_MATRIX},{0x08,0x40,KT_MATRIX},{0x0e,0x20,KT_MATRIX},{0x08,0x20,KT_MATRIX},{0x0e,0x10,KT_MATRIX}}, // 4 5 6 7 S
 {{0x0f,0x40,KT_MATRIX},{0x07,0x40,KT_MATRIX},{0x0f,0x20,KT_MATRIX},{0x07,0x20,KT_MATRIX},{0x07,0x10,KT_MATRIX}}, // 0 1 2 3 =
};
static unsigned char g_down[5][5];     // stisknute tlacitko (dotyk/klavesa)
static int g_int_req = 0, g_reset_req = 0;

// IN 0xFA: slozi row-bity vsech stisknutych klaves v aktualnim sloupci (aktivni v nule)
int zxin(int port){
    switch (port & 0xFF){
        case 0x05: return 0x0a;
        case 0xFA: {
            unsigned char v = 0xFF;
            for (int r = 0; r < 5; r++) for (int c = 0; c < 5; c++)
                if (g_down[r][c] && KEYMAP[r][c].type == KT_MATRIX && KEYMAP[r][c].col == LEDcontrol)
                    v &= ~KEYMAP[r][c].bit;
            return v;
        }
    }
    return 0xFF;
}
// OUT: 0xFA = vyber pozice/sloupce, 0xF8 = segmenty do vybrane pozice
void zxout(int port, int value){
    switch (port & 0xFF){
        case 0xFA: LEDcontrol = value & 0x0F; break;
        case 0xF8:
            if (LEDcontrol >= 0x07 && LEDcontrol <= 0x0F){ int p=0x0F-LEDcontrol; g_seg[p]=(unsigned char)value; g_acc[p] &= (unsigned char)value; }
            break;
    }
}

// ============================ framebuffer (na vysku) =====================
#define FB_W 320
#define FB_H 240
static uint16_t *g_fb;
static uint16_t g_lg[PMI_W * PMI_H];           // logicke platno 240x320
static uint16_t g_skin[PMI_W * PMI_H];         // aktualni pozadi (vestavene nebo nactene)
#define RGB(r,g,b) (uint16_t)((((r)>>3)<<11)|(((g)>>2)<<5)|((b)>>3))
static inline void lpx(int x, int y, uint16_t c){ if ((unsigned)x < PMI_W && (unsigned)y < PMI_H) g_lg[y*PMI_W+x] = c; }
static void lfill(int x,int y,int w,int h,uint16_t c){ for (int j=0;j<h;j++) for (int i=0;i<w;i++) lpx(x+i,y+j,c); }
// logicke 240x320 -> fb 320x240 (fb_x = 319 - ly, fb_y = lx) - shodne s ostatnimi PAX aplikacemi
static void present(void){
    if (!g_fb) return;
    for (int ly = 0; ly < PMI_H; ly++){ const uint16_t *s = g_lg + ly*PMI_W; int fx = FB_W-1-ly;
        for (int lx = 0; lx < PMI_W; lx++) g_fb[lx*FB_W + fx] = s[lx]; }
}

// ============================ 7-segmentovka ==============================
// segmenty: bit0=a bit1=b bit2=c bit3=d bit4=e bit5=f bit6=g (aktivni v nule)
static const uint16_t SEG_ON = RGB(255,48,36), SEG_OFF = RGB(44,10,10);
static void vseg(int x,int y,int len,int t,uint16_t c){ for (int j=0;j<len;j++) for (int i=0;i<t;i++) lpx(x+i,y+j,c); }
static void hseg(int x,int y,int len,int t,uint16_t c){ for (int j=0;j<t;j++) for (int i=0;i<len;i++) lpx(x+i,y+j,c); }
static void draw_digit(int dx,int dy,int w,int h,unsigned char seg){
    int t = 3, l = w - 4, vl = (h-6)/2;
    #define ON(b) (((~seg)&(b))?SEG_ON:SEG_OFF)
    hseg(dx+3, dy,            l, t, ON(0x01));                 // a
    vseg(dx+w-t, dy+3,        vl, t, ON(0x02));                // b
    vseg(dx+w-t, dy+3+vl+1,   vl, t, ON(0x04));                // c
    hseg(dx+3, dy+h-t,        l, t, ON(0x08));                 // d
    vseg(dx, dy+3+vl+1,       vl, t, ON(0x10));                // e
    vseg(dx, dy+3,            vl, t, ON(0x20));                // f
    hseg(dx+3, dy+3+vl-t/2,   l, t, ON(0x40));                 // g
    #undef ON
}

// ============================ text + prekryv + programy ===================
static long now_us(void);
static void text8sc(int x,int y,const char*st,uint16_t c,int sc){
    for(;*st;st++,x+=8*sc){ unsigned ch=(unsigned char)*st; if(ch<32||ch>127)ch='?';
        for(int r=0;r<8;r++) for(int k=0;k<8;k++) if(font8x8_basic[ch-32][r]&(1<<k))
            for(int jy=0;jy<sc;jy++) for(int jx=0;jx<sc;jx++) lpx(x+k*sc+jx,y+r*sc+jy,c); }
}
static void text8(int x,int y,const char*st,uint16_t c){ text8sc(x,y,st,c,1); }
static int text8w(const char*s){ return (int)strlen(s)*8; }

// programy do patice 0x0400 (1 KB): vestavene banky z ROM2 + .bin ze slozek
#define MAXPROG 32
typedef struct { char name[20]; unsigned char buf[1024]; int addr; int len; } prog_t;
static prog_t g_prog[MAXPROG]; static int g_nprog=0, g_prog_idx=0;
static void add_prog_mem(const char*name,const unsigned char*pp,int addr,int len){
    if(g_nprog>=MAXPROG) return; snprintf(g_prog[g_nprog].name,20,"%s",name);
    memcpy(g_prog[g_nprog].buf,pp,1024); g_prog[g_nprog].addr=addr; g_prog[g_nprog].len=len?len:1024; g_nprog++;
}
static void scan_progs(const char*dir){
    DIR*d=opendir(dir); if(!d) return; struct dirent*e;
    while((e=readdir(d)) && g_nprog<MAXPROG){
        const char*x=strrchr(e->d_name,'.'); if(!x||(strcasecmp(x,".bin")&&strcasecmp(x,".rom"))) continue;
        char pth[512]; snprintf(pth,sizeof pth,"%s/%s",dir,e->d_name);
        FILE*f=fopen(pth,"rb"); if(!f) continue;
        memset(g_prog[g_nprog].buf,0xFF,1024); int rl=fread(g_prog[g_nprog].buf,1,1024,f); fclose(f);
        g_prog[g_nprog].len = rl>0?rl:1024;
        int dup=0; for(int k=0;k<g_nprog;k++) if(!memcmp(g_prog[k].buf,g_prog[g_nprog].buf,1024)){dup=1;break;}
        if(dup) continue;                          // stejny obsah uz mame (napr. vestaveny) -> preskoc
        int n=(int)(x-e->d_name); if(n>19)n=19; char nm[20]; memcpy(nm,e->d_name,n); nm[n]=0;
        for(char*q=nm;*q;q++)*q=toupper((unsigned char)*q);
        snprintf(g_prog[g_nprog].name,20,"%s",nm);
        g_prog[g_nprog].addr = (strstr(nm,"1C00")||strstr(nm,"RAM")) ? 0x1C00 : 0x0400;
        g_nprog++;
    }
    closedir(d);
}
static char g_omsg[32]; static long g_oms=0;
static void overlay(const char*m){ snprintf(g_omsg,sizeof g_omsg,"%s",m); g_oms=now_us()+1500000; }
static void cpu_reset(void);
static void ram_demo_restore(void);
static void load_prog(int i){
    if(i<0||i>=g_nprog) return; g_prog_idx=i;
    int a = g_prog[i].addr ? g_prog[i].addr : 0x0400;
    int ln = g_prog[i].len>0 ? g_prog[i].len : 1024;
    memcpy(&memory[a], g_prog[i].buf, ln);
    if (a != 0x1C00) ram_demo_restore();     // bezici text zustava v RAM u vsech EPROM programu
    cpu_reset(); memset(g_seg,0xFF,sizeof g_seg); memset(g_acc,0xFF,sizeof g_acc);
    overlay(g_prog[i].name);
}
static void cycle_prog(int dir){ if(g_nprog==0) return; load_prog(((g_prog_idx+dir)%g_nprog+g_nprog)%g_nprog); }
static int g_help=0;

// ============================ kresleni ramce ============================
static void render(void){
    memcpy(g_lg, g_skin, sizeof g_lg);
    // 9 cislic v displejovem okne
    int n = 9, pad = 10;
    int cw = (PMI_DW - 2*pad) / n;           // sirka bunky
    int dw = cw - 5, dh = PMI_DH - 20;
    for (int i = 0; i < n; i++){
        int dx = PMI_DX + pad + i*cw + 2;
        int dy = PMI_DY + (PMI_DH - dh)/2;
        draw_digit(dx, dy, dw, dh, g_acc[i]);
    }
    memset(g_acc, 0xFF, sizeof g_acc);          // novy snimek = zacni akumulovat znovu
    // zvyrazneni stisknuteho tlacitka
    for (int r = 0; r < 5; r++) for (int c = 0; c < 5; c++) if (g_down[r][c]){
        int x = PMI_KX0 + c*PMI_KPX, y = PMI_KY0 + r*PMI_KPY;
        for (int j = 0; j < PMI_BH-2; j++) for (int i = 0; i < PMI_BW; i++){
            int px = x+i, py = y+j; if ((unsigned)px<PMI_W && (unsigned)py<PMI_H){
                uint16_t v = g_lg[py*PMI_W+px];                  // zesvetli (prikres bilou 25%)
                int rr=((v>>11)&31), gg=((v>>5)&63), bb=(v&31);
                rr+=(31-rr)/4; gg+=(63-gg)/4; bb+=(31-bb)/4;
                g_lg[py*PMI_W+px]=(uint16_t)((rr<<11)|(gg<<5)|bb);
            }
        }
    }
    // kratky nazev (prepnuti skinu/ROM)
    if (g_oms){ if (now_us() < g_oms){ int w=text8w(g_omsg)*2+16, x=(PMI_W-w)/2; if(x<2)x=2; int y=PMI_DY+PMI_DH+8;
            lfill(x,y,w,26, RGB(0,0,0)); text8sc(x+8,y+5,g_omsg,RGB(255,220,80),2); } else g_oms=0; }
    // napoveda
    if (g_help){
        lfill(10,PMI_DY+8,PMI_W-20,PMI_H-PMI_DY-20, RGB(8,8,14));
        const char*HLP[]={
            "PMI-80    TESLA 1982",
            "A little marvel of its",
            "day: Czechoslovakia's",
            "own single-board",
            "teaching computer, back",
            "when a computer was a",
            "rare wonder. Tesla",
            "MHB8080A (i8080 clone)",
            "1.111 MHz, 1 KiB RAM,",
            "1 KiB ROM, 9 LED digits.",
            "Many coders began here.",
            "",
            "CONTROLS:",
            "touch = keys",
            "FUNC = shift (A-F)",
            "yellow = EX",
            "swipe L/R = skins",
            "swipe up/down = programs",
            "run a program: EX 0400 =",
            "red X = exit",
            "tap logo = close" };
        int y=PMI_DY+6; for(int i=0;i<(int)(sizeof HLP/sizeof HLP[0]);i++){ text8(14,y,HLP[i], (i==0||i==12)?RGB(255,220,80):RGB(205,205,215)); y+=11; }
    }
    present();
}

// ============================ skiny =====================================
#define MAXSKIN 16
static char *g_skins[MAXSKIN]; static int g_nskin = 0, g_skin_idx = 0;   // -1 = vestaveny
static void load_builtin(void){ memcpy(g_skin, pmi_skin, sizeof g_skin); }
static uint32_t rd32(const uint8_t*p){return p[0]|p[1]<<8|p[2]<<16|(uint32_t)p[3]<<24;}
static uint16_t rd16b(const uint8_t*p){return p[0]|p[1]<<8;}
// 24bit BMP 240x320 -> g_skin; vraci 0 OK
static int load_bmp(const char *path){
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    static uint8_t hd[54]; if (fread(hd,1,54,f)!=54 || hd[0]!='B'||hd[1]!='M'){ fclose(f); return -1; }
    uint32_t off=rd32(hd+10); int w=(int)rd32(hd+18),h=(int)rd32(hd+22),bpp=rd16b(hd+28);
    if (w!=PMI_W || (h!=PMI_H && h!=-PMI_H) || bpp!=24){ fclose(f); return -1; }
    int flip = h>0; if (h<0) h=-h;
    int stride = ((w*3+3)/4)*4;
    uint8_t *row = malloc(stride); if (!row){ fclose(f); return -1; }
    for (int y=0;y<h;y++){
        fseek(f, off + (long)stride*(flip? h-1-y : y), SEEK_SET);
        if (fread(row,1,stride,f)!=(size_t)stride) break;
        for (int x=0;x<w;x++) g_skin[y*PMI_W+x] = RGB(row[x*3+2],row[x*3+1],row[x*3]);
    }
    free(row); fclose(f);
    return 0;
}
static void scan_skins(const char *dir){
    DIR *d=opendir(dir); if(!d) return; struct dirent *e;
    while ((e=readdir(d)) && g_nskin<MAXSKIN){
        const char *x=strrchr(e->d_name,'.'); if(!x||strcasecmp(x,".bmp")) continue;
        char p[512]; snprintf(p,sizeof p,"%s/%s",dir,e->d_name); g_skins[g_nskin++]=strdup(p);
    }
    closedir(d);
}
static void apply_skin(int idx){
    if (idx < 0 || g_nskin==0){ load_builtin(); g_skin_idx=-1; return; }
    if (load_bmp(g_skins[idx])==0) g_skin_idx=idx; else { load_builtin(); g_skin_idx=-1; }
}
static void cycle_skin(int dir){
    int total = g_nskin + 1;                 // +1 vestaveny
    int cur = (g_skin_idx < 0) ? g_nskin : g_skin_idx;
    int nx = ((cur + dir) % total + total) % total;
    apply_skin(nx == g_nskin ? -1 : nx);
}

// ============================ vstup =====================================
#define SC_ESC 223
static int g_kfd=-1, g_tfd=-1, g_tx,g_ty,g_tdown,g_tprev;
static int g_sx,g_sy,g_swipe;   // zacatek tahu + smer swipu (prepinani skinu)
static void set_key(int r,int c,int on){
    if (r<0||r>4||c<0||c>4) return;
    g_down[r][c]=on?1:0;
    if (on){ if (KEYMAP[r][c].type==KT_RESET) g_reset_req=1; else if (KEYMAP[r][c].type==KT_INT) g_int_req=1; }
}
// dotyk na logickou pozici -> tlacitko
static void touch_at(int lx,int ly){
    if (g_help){ g_help=0; return; }                         // napoveda otevrena -> zavri
    if (lx < 36 && ly < 34){ g_help=1; return; }             // klepnuti na logo = napoveda
    int c = (lx - PMI_KX0 + 2) / PMI_KPX;
    int r = (ly - PMI_KY0 + 2) / PMI_KPY;
    if (r<0||r>4||c<0||c>4) return;
    int bx = PMI_KX0 + c*PMI_KPX, by = PMI_KY0 + r*PMI_KPY;
    if (lx<bx-3||lx>bx+PMI_BW+3||ly<by-3||ly>by+PMI_BH+3) return;
    set_key(r,c,1);
}
static void clear_all(void){ memset(g_down,0,sizeof g_down); }
// precte /dev/tp (fb souradnice) -> logicke 240x320 (lx=fb_y, ly=319-fb_x)
static void poll_touch(void){
    if (g_tfd<0) return; struct input_event ev;
    while (read(g_tfd,&ev,sizeof ev)==sizeof ev){
        if (ev.type==EV_ABS){ if(ev.code==ABS_X||ev.code==ABS_MT_POSITION_X) g_tx=ev.value; if(ev.code==ABS_Y||ev.code==ABS_MT_POSITION_Y) g_ty=ev.value; }
        else if (ev.type==EV_KEY && ev.code==BTN_TOUCH) g_tdown=ev.value?1:0;
        else if (ev.type==EV_SYN){
            int lx=g_ty, ly=FB_W-1-g_tx;                 // fb -> logicke 240x320
            if (g_tdown && !g_tprev){ g_sx=lx; g_sy=ly; g_swipe=0; clear_all(); touch_at(lx,ly); }  // stisk
            else if (g_tdown && g_tprev){                // tah: vodorovne = skin, svisle = program
                if (!g_swipe){
                    int dx=lx-g_sx, dy=ly-g_sy;
                    if (abs(dx)>40 && abs(dx)>2*abs(dy)){ g_swipe = dx>0?1:-1; clear_all(); }
                    else if (abs(dy)>40 && abs(dy)>2*abs(dx)){ g_swipe = dy>0?3:2; clear_all(); } // 2=nahoru 3=dolu
                }
            }
            else if (!g_tdown && g_tprev){               // pusteni
                if (g_swipe==1) cycle_skin(1); else if (g_swipe==-1) cycle_skin(-1);
                else if (g_swipe==2) cycle_prog(-1); else if (g_swipe==3) cycle_prog(1);
                clear_all();
            }
            g_tprev=g_tdown;
        }
    }
}
// PAX klavesnice (bonus k dotyku). Zluta = EX. FUNC = shift na dalsi klavesy.
// mrizka (r*5+c): RE0 I1 EX2 R3 BR4 / C5 D6 E7 F8 M9 / 8=10 9=11 A12 B13 L14 /
//                 4=15 5=16 6=17 7=18 S19 / 0=20 1=21 2=22 3=23 ==24
#define SC_YEL 14
#define SC_FUNC 102
#define SC_GREEN 28
#define NONE (-1)
// plain: scancode -> bunka; func: scancode -> bunka (shift)
static int pad_cell(int code, int func){
    switch (code){
        case 2:  return func? 13 : 21;   // 1 -> B / 1
        case 3:  return func? 5  : 22;   // 2 -> C / 2
        case 4:  return func? 6  : 23;   // 3 -> D / 3
        case 5:  return func? 7  : 15;   // 4 -> E / 4
        case 6:  return func? 8  : 16;   // 5 -> F / 5
        case 7:  return func? 3  : 17;   // 6 -> R / 6
        case 8:  return func? 9  : 18;   // 7 -> M / 7
        case 9:  return func? 0  : 10;   // 8 -> RE / 8
        case 10: return func? 14 : 11;   // 9 -> L / 9
        case 11: return func? 12 : 20;   // 0 -> A / 0
        case SC_YEL:   return func? 1 : 2;   // zluta -> I(func) / EX
        case SC_GREEN: return func? 19 : 24; // zelena -> S(func) / =
    }
    return NONE;
}
static int g_quit=0, g_func=0;
static int g_scan_cell[256];                 // ktera bunka je drzena kterym scancodem (-1)
static void poll_keypad(void){
    if (g_kfd<0) return; struct input_event ev;
    while (read(g_kfd,&ev,sizeof ev)==sizeof ev){
        if (ev.type!=EV_KEY) continue;
        int code=ev.code, val=ev.value;
        if (code==SC_ESC){ if(val==1) g_quit=1; continue; }
        if (code==SC_FUNC){ g_func = val?1:0; continue; }     // shift, sam nic nemacka
        if (code<0||code>255) continue;
        if (val==1){
            int cell = pad_cell(code, g_func);
            g_scan_cell[code]=cell;
            if (cell>=0) set_key(cell/5, cell%5, 1);
        } else if (val==0){
            int cell = g_scan_cell[code]; g_scan_cell[code]=NONE;
            if (cell>=0) set_key(cell/5, cell%5, 0);
        }
    }
}

// ============================ hw reset / preruseni ======================
static void ram_demo_restore(void){ memcpy(&memory[0x1C00], PMI_RAMDEMO, PMI_RAMDEMO_LEN); }
static void cpu_reset(void){ Z80Reset(&g_state); g_state.pc = 0; LEDcontrol=0; }

// ============================ _init =====================================
static long now_us(void){ struct timeval t; gettimeofday(&t,NULL); return t.tv_sec*1000000L+t.tv_usec; }

void _init(void){
    // framebuffer
#ifdef PMI_HOSTTEST
    static uint16_t hostfb[FB_W*FB_H]; g_fb = hostfb;
#else
    int fd = open("/dev/fb", O_RDWR);
    if (fd>=0){ g_fb = mmap(0, FB_W*FB_H*2, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0); if (g_fb==MAP_FAILED) g_fb=NULL; }
    if (!g_fb){ printf("[PMI] fb se nepodarilo otevrit\n"); return; }
    g_kfd = open("/dev/keypad", O_RDONLY|O_NONBLOCK);
    g_tfd = open("/dev/tp", O_RDONLY|O_NONBLOCK);
#endif

    // pamet + ROM + program
    memory = malloc(0x10000); memset(memory,0,0x10000);
    memcpy(&memory[0x0000], &ROM[0], 1024);        // monitor
    memcpy(&memory[0x0400], &ROM2[0x1000], 1024);  // EPROM socket (uvodni "PMI-80")
    memset(g_seg, 0xFF, sizeof g_seg); memset(g_acc, 0xFF, sizeof g_acc);

    // programy (ROM): zabudovane (pmi_progs.h) + vlastni .bin ze slozek
    for (int i=0;i<PMI_NBUILTIN;i++) add_prog_mem(PMI_BUILTIN[i].name, PMI_BUILTIN[i].data, PMI_BUILTIN[i].addr, PMI_BUILTIN[i].len);
    scan_progs("/data/app/MAINAPP/pmi80/roms");
    scan_progs("/mnt/sdcard/pmi80");
    g_prog_idx=0;
    // bezici text (Blackhead) do RAM 0x1C00 - vychozi u vsech programu; + prvni EPROM program do patice
    ram_demo_restore();
    for (int i=0;i<g_nprog;i++) if (g_prog[i].addr==0x0400){ memcpy(&memory[0x0400], g_prog[i].buf, g_prog[i].len); g_prog_idx=i; break; }

    // skiny
    load_builtin(); g_skin_idx=-1;
    scan_skins("/data/app/MAINAPP/pmi80/skins");
    scan_skins("/mnt/sdcard/pmi80");

    for (int i=0;i<256;i++) g_scan_cell[i]=-1;
    cpu_reset();
    printf("[PMI] start, skinu %d (+vestaveny)\n", g_nskin);

    const long frame_us = 20000;                   // ~50 fps
    long t_next = now_us();
    // 8080 ~1.111 MHz -> cyklu na snimek
    const int cyc_per_frame = 1111000 / 50;
    long frames = 0; (void)frames;
    while (!g_quit){
#ifdef PMI_HOSTTEST
        extern int pmi_host_hook(long);
        int hk = pmi_host_hook(frames); if (hk==-2) break;
#endif
        poll_touch();
        poll_keypad();
        if (g_reset_req){ g_reset_req=0; ram_demo_restore(); cpu_reset(); memset(g_seg,0xFF,sizeof g_seg); memset(g_acc,0xFF,sizeof g_acc); }
        if (g_int_req){ g_int_req=0; Z80Interrupt(&g_state, 0xFF, NULL); }   // RST7 (I)
        int c = 0; while (c < cyc_per_frame) c += Z80Emulate(&g_state, 2000, NULL);
        render();
        frames++;
#ifndef PMI_HOSTTEST
        long t = now_us();
        t_next += frame_us;
        if (t_next > t) usleep(t_next - t); else if (t - t_next > 100000) t_next = t;
#endif
    }
    // uklid
    for (int i=0;i<PMI_W*PMI_H;i++) g_lg[i]=0; present();
    if (g_kfd>=0) close(g_kfd);
    if (g_tfd>=0) close(g_tfd);
    printf("[PMI] konec\n");
}

int main(void){ _init(); return 0; }
