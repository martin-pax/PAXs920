// ======================================================================
// fbterm_microprint_v2_rgb565.c
// ANSI/VT100 → ZX PRINT64 (4×8) → /dev/fb (RGB565), CP437 box fix, 16+16 barev
// - čte ./fbterm.log (replay)
// - správné barvy (SGR 30–37/40–47/90–97/100–107), invert (7/27)
// - CP437 „latin“ (Ú Ä ³ ° ¿ …) → Unicode boxy/stíny (┌─│┐ ░▒▓)
// - per-cell uložení fg/bg, aby barvy seděly i po flushi
// - pauza 20 µs/znak
// Martin Černý OK1VHB, 2025
// ======================================================================

#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <unistd.h>
#include <errno.h>

// ----------------------------- Nastavení -------------------------------
#define FB_DEVICE          "/dev/fb"       // změň na "/dev/fb0" dle potřeby
#define INPUT_FILE         "bbstext.txt"
#define CELL_W             4
#define CELL_H             8
#define COLS               80
#define ROWS               30
#define MAX_INPUT          1048576         // 1 MB pro jistotu
#define REPL_CHAR          '.'
#define PER_CHAR_DELAY_US  200             // 0.02 ms = 20 µs

// ----------------------------- Pomocné --------------------------------
#define C565(r,g,b)  (uint16_t)((((r)&0xF8)<<8) | (((g)&0xFC)<<3) | (((b)&0xF8)>>3))

static inline uint16_t clamp565(uint16_t c){ return c; }

// -------------------------- ZX PRINT64 font ----------------------------
static const uint8_t p64_charset[48][7] = {
 {2,2,2,2,0,2,0}, {80,82,7,2,7,2,0},
 {37,113,66,114,20,117,32}, {34,84,32,96,80,96,0},
 {36,66,66,66,66,36,0}, {0,82,34,119,34,82,0},
 {0,0,0,7,32,32,64}, {1,1,2,2,100,100,0},
 {34,86,82,82,82,39,0}, {34,85,18,33,69,114,0},
 {87,84,118,17,21,18,0}, {55,65,97,82,84,36,0},
 {34,85,37,83,85,34,0}, {0,2,32,0,34,2,4},
 {0,16,39,64,39,16,0}, {2,69,33,18,32,66,0},
 {98,149,183,181,133,101,0}, {98,85,100,84,85,98,0},
 {103,84,86,84,84,103,0}, {114,69,116,71,69,66,0},
 {87,82,114,82,82,87,0}, {53,21,22,21,85,37,0},
 {69,71,71,69,69,117,0}, {82,85,117,117,85,82,0},
 {98,85,85,103,71,67,0}, {98,85,82,97,85,82,0},
 {117,37,37,37,37,34,0}, {85,85,85,87,39,37,0},
 {85,85,37,82,82,82,0}, {119,20,36,36,68,119,0},
 {71,65,33,33,17,23,0}, {32,112,32,32,32,47,0},
 {32,86,65,99,69,115,0}, {64,66,101,84,85,98,0},
 {16,18,53,86,84,35,0}, {32,82,69,101,67,69,2},
 {66,64,102,82,82,87,0}, {20,4,53,22,21,85,32},
 {64,69,71,71,85,37,0}, {0,98,85,85,85,82,0},
 {0,99,85,85,99,65,65}, {0,99,84,66,65,70,0},
 {64,117,69,69,85,34,0}, {0,85,85,87,39,37,0},
 {0,85,85,35,81,85,2}, {0,113,18,38,66,113,0},
 {32,36,34,35,34,36,0}, {6,169,86,12,6,9,6}
};

static void p64_decode(uint8_t out[8], unsigned char ch){
    memset(out,0,8);
    if(ch<32||ch>127) return;
    int idx=(ch-32)/2, side=(ch-32)&1;
    const uint8_t *src=p64_charset[idx];
    for(int r=0;r<7;r++){
        uint8_t b=src[r];
        uint8_t nib = side ? (b&0x0F) : (b>>4);
        out[r+1] = nib & 0x0F;
    }
}

// ------------------------- RGB565 paleta ANSI --------------------------
static const uint16_t ansi_palette[16] = {
    C565(0,0,0),        // 0 black
    C565(170,0,0),      // 1 red
    C565(0,170,0),      // 2 green
    C565(170,85,0),     // 3 yellow (DOS-ish orange)
    C565(0,0,170),      // 4 blue
    C565(170,0,170),    // 5 magenta
    C565(0,170,170),    // 6 cyan
    C565(220,220,220),  // 7 light grey
    C565(85,85,85),     // 8 dark grey
    C565(255,85,85),    // 9 bright red
    C565(85,255,85),    // 10 bright green
    C565(255,255,85),   // 11 bright yellow
    C565(85,85,255),    // 12 bright blue
    C565(255,85,255),   // 13 bright magenta
    C565(85,255,255),   // 14 bright cyan
    C565(255,255,255)   // 15 white
};

// --------------------------- Framebuffer -------------------------------
static uint16_t *g_fb=NULL;
static int g_pitch=0, g_xres=0, g_yres=0;

static void fb_clear(uint16_t color){
    for(int y=0;y<g_yres;y++){
        uint16_t *row = g_fb + y*g_pitch;
        for(int x=0;x<g_xres;x++) row[x]=color;
    }
}

// --------------------------- Box / Shade -------------------------------
static void make_box_rows(uint8_t out[8], uint16_t cp){
    memset(out,0,8);
    switch(cp){
        case 0x2500: case 0x2550: out[3]=0x0F; break;                 // ─ ═
        case 0x2502: case 0x2551: for(int y=0;y<8;y++) out[y]=0x08; break; // │ ║
        case 0x250C: out[3]=0x0F; for(int y=0;y<4;y++) out[y]|=0x08; break; // ┌
        case 0x2510: out[3]=0x0F; for(int y=0;y<4;y++) out[y]|=0x01; break; // ┐
        case 0x2514: out[3]=0x0F; for(int y=3;y<8;y++) out[y]|=0x08; break; // └
        case 0x2518: out[3]=0x0F; for(int y=3;y<8;y++) out[y]|=0x01; break; // ┘
        case 0x252C: out[3]=0x0F; break; // ┬
        case 0x2534: out[3]=0x0F; break; // ┴
        case 0x251C: for(int y=0;y<8;y++) out[y]=0x08; out[3]|=0x07; break; // ├
        case 0x2524: for(int y=0;y<8;y++) out[y]=0x01; out[3]|=0x0E; break; // ┤
        case 0x253C: out[3]=0x0F; for(int y=0;y<8;y++) out[y]|=0x08; break; // ┼
        default: out[3]=0x0F; break;
    }
}

static void make_shade_rows(uint8_t out[8], uint16_t cp){
    memset(out,0,8);
    if(cp==0x2591){ // ░
        for(int y=0;y<8;y++) out[y] = (y&1)?0x0A:0x05;
    }else if(cp==0x2592){ // ▒
        for(int y=0;y<8;y++) out[y] = (y&1)?0x0F:0x00;
    }else if(cp==0x2593){ // ▓
        for(int y=0;y<8;y++) out[y] = 0x0F;
    }
}

// CP437 „latin“ → Unicode boxy/stíny
static uint16_t map_legacy_box(uint16_t cp){
    switch(cp){
        // Light box lines (CP437)
        case 0xC4: return 0x2500; // ─
        case 0xB3: return 0x2502; // │
        case 0xDA: return 0x250C; // ┌
        case 0xBF: return 0x2510; // ┐
        case 0xC0: return 0x2514; // └
        case 0xD9: return 0x2518; // ┘
        case 0xC3: return 0x251C; // ├
        case 0xB4: return 0x2524; // ┤
        case 0xC2: return 0x252C; // ┬
        case 0xC1: return 0x2534; // ┴
        case 0xC5: return 0x253C; // ┼
        // double lines
        case 0xCD: return 0x2550; // ═
        case 0xBA: return 0x2551; // ║
        case 0xC9: return 0x2554; // ╔
        case 0xBB: return 0x2557; // ╗
        case 0xC8: return 0x255A; // ╚
        case 0xBC: return 0x255D; // ╝
        case 0xCC: return 0x2560; // ╠
        case 0xB9: return 0x2563; // ╣
        case 0xCB: return 0x2566; // ╦
        case 0xCA: return 0x2569; // ╩
        case 0xCE: return 0x256C; // ╬
        // shaded blocks
        case 0xB0: return 0x2591; // ░
        case 0xB1: return 0x2592; // ▒
        case 0xB2: return 0x2593; // ▓
        default: return cp;
    }
}


// ----------------------------- Screen ---------------------------------
typedef struct {
    uint16_t cp;        // Unicode (nebo ASCII) kód bodu
    uint16_t fg, bg;    // barvy buněk v RGB565
    uint8_t  dirty;
} Cell;

static Cell screen[ROWS][COLS];
static int cur_r=0, cur_c=0;

// aktuální SGR stav
static uint16_t cur_fg = C565(220,220,220); // výchozí světlá
static uint16_t cur_bg = C565(0,0,0);
static int cur_reverse = 0;

static void screen_reset(void){
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            screen[r][c].cp=' ';
            screen[r][c].fg=cur_fg;
            screen[r][c].bg=cur_bg;
            screen[r][c].dirty=1;
        }
    cur_r=cur_c=0;
}

static void put_cp(uint16_t cp){
    if(cur_r<0||cur_r>=ROWS||cur_c<0||cur_c>=COLS) return;
    uint16_t fg=cur_fg, bg=cur_bg;
    if(cur_reverse){ uint16_t t=fg; fg=bg; bg=t; }
    screen[cur_r][cur_c].cp = cp;
    screen[cur_r][cur_c].fg = fg;
    screen[cur_r][cur_c].bg = bg;
    screen[cur_r][cur_c].dirty = 1;
    cur_c++;
    if(cur_c>=COLS){ cur_c=0; cur_r++; if(cur_r>=ROWS) cur_r=ROWS-1; }
    usleep(PER_CHAR_DELAY_US); // 0.02 ms
}

// --------------------------- Vykreslení -------------------------------
static void draw_rows_bitmap(int col,int row,const uint8_t r8[8],uint16_t fg,uint16_t bg){
    int x=col*CELL_W, y=row*CELL_H;
    for(int yy=0;yy<8;yy++){
        uint8_t bits=r8[yy]&0x0F;
        uint16_t *dst=g_fb + (y+yy)*g_pitch + x;
        for(int xx=0;xx<4;xx++){
            dst[xx] = (bits&(1<<(3-xx))) ? fg : bg;
        }
    }
}

static void flush_dirty(void){
    for(int r=0;r<ROWS;r++){
        for(int c=0;c<COLS;c++){
            if(!screen[r][c].dirty) continue;
            uint16_t cp=screen[r][c].cp;
            uint16_t fg=screen[r][c].fg, bg=screen[r][c].bg;

            if((cp>=0x2500 && cp<=0x257F) || cp==0x2591 || cp==0x2592 || cp==0x2593){
                uint8_t rows[8];
                if(cp==0x2591||cp==0x2592||cp==0x2593) make_shade_rows(rows,cp);
                else make_box_rows(rows,cp);
                draw_rows_bitmap(c,r,rows,fg,bg);
            }else{
                uint8_t rows[8];
                unsigned char ch = (cp>=32&&cp<=126)?(unsigned char)cp:' ';
                p64_decode(rows,ch);
                draw_rows_bitmap(c,r,rows,fg,bg);
            }
            screen[r][c].dirty=0;
        }
    }
}

// -------------------------- UTF-8 dekódování --------------------------
// -------------------------- UTF-8 + CP437 fallback --------------------------
static int utf8_decode(const unsigned char *s, size_t n, size_t *used) {
    *used = 0;
    if (n == 0) return -1;
    unsigned char c = s[0];

    // čisté ASCII
    if (c < 0x80) {
        *used = 1;
        return c;
    }

    // CP437 fallback: jednobajtový znak
    if (c >= 0x80) {
        *used = 1;
        return c;  // necháme map_legacy_box převést
    }

    // UTF-8 víc bajtů (prakticky nepoužito pro DOS logy)
    *used = 1;
    return REPL_CHAR;
}


// ------------------------------ CSI parser ----------------------------
static void set_default_colors(void){
    cur_fg = C565(220,220,220);
    cur_bg = C565(0,0,0);
    cur_reverse = 0;
}
static void csi_apply(char cmd,int*p,int n){
    if(cmd=='m'){ // SGR
        if(n==0){ set_default_colors(); return; }
        for(int i=0;i<n;i++){
            int v=p[i];
            if(v==0){ set_default_colors(); continue; }
            if(v==7){ cur_reverse=1; continue; }
            if(v==27){ cur_reverse=0; continue; }
            if(v==39){ cur_fg=C565(220,220,220); continue; }
            if(v==49){ cur_bg=C565(0,0,0); continue; }
            if(v>=30 && v<=37){ cur_fg = ansi_palette[v-30]; continue; }
            if(v>=40 && v<=47){ cur_bg = ansi_palette[v-40]; continue; }
            if(v>=90 && v<=97){ cur_fg = ansi_palette[(v-90)+8]; continue; }
            if(v>=100 && v<=107){ cur_bg = ansi_palette[(v-100)+8]; continue; }
            // bold (1) by šlo řešit mapováním 30–37 → 90–97, ale logy z DOS to moc nepoužívají
            if(v==1){ // jednoduchý "brighten" – přemapuj do světlé varianty, pokud je tmavá
                for(int k=0;k<8;k++){
                    if(cur_fg==ansi_palette[k]){ cur_fg = ansi_palette[k+8]; break; }
                }
                continue;
            }
        }
        return;
    }
    if(cmd=='H'||cmd=='f'){
        int r=(n>=1&&p[0]>0)?p[0]-1:0;
        int c=(n>=2&&p[1]>0)?p[1]-1:0;
        if(r<0)r=0;if(r>=ROWS)r=ROWS-1;
        if(c<0)c=0;if(c>=COLS)c=COLS-1;
        cur_r=r; cur_c=c; return;
    }
    if(cmd=='J'){ // ED
        int mode=(n>=1)?p[0]:0;
        if(mode==2){
            for(int y=0;y<ROWS;y++)
                for(int x=0;x<COLS;x++)
                    screen[y][x].cp=' ',screen[y][x].fg=cur_fg,screen[y][x].bg=cur_bg,screen[y][x].dirty=1;
        }else{ // 0: od kurzoru dál
            for(int x=cur_c;x<COLS;x++){
                screen[cur_r][x].cp=' '; screen[cur_r][x].fg=cur_fg; screen[cur_r][x].bg=cur_bg; screen[cur_r][x].dirty=1;
            }
            for(int y=cur_r+1;y<ROWS;y++)
                for(int x=0;x<COLS;x++)
                    screen[y][x].cp=' ',screen[y][x].fg=cur_fg,screen[y][x].bg=cur_bg,screen[y][x].dirty=1;
        }
        return;
    }
    if(cmd=='K'){ // EL (0 .. do konce řádku)
        for(int x=cur_c;x<COLS;x++){
            screen[cur_r][x].cp=' '; screen[cur_r][x].fg=cur_fg; screen[cur_r][x].bg=cur_bg; screen[cur_r][x].dirty=1;
        }
        return;
    }
    if(cmd=='A'){ int k=(n>=1&&p[0]>0)?p[0]:1; cur_r-=k; if(cur_r<0) cur_r=0; return; }
    if(cmd=='B'){ int k=(n>=1&&p[0]>0)?p[0]:1; cur_r+=k; if(cur_r>=ROWS) cur_r=ROWS-1; return; }
    if(cmd=='C'){ int k=(n>=1&&p[0]>0)?p[0]:1; cur_c+=k; if(cur_c>=COLS) cur_c=COLS-1; return; }
    if(cmd=='D'){ int k=(n>=1&&p[0]>0)?p[0]:1; cur_c-=k; if(cur_c<0) cur_c=0; return; }
}

// ----------------------------- Statistika -----------------------------
static struct {
    unsigned long total_bytes;
    unsigned long esc_seq;
    unsigned long chars_ascii;
    unsigned long chars_box;
    unsigned long chars_shade;
    unsigned long sgr_count;
} stats;

// ------------------------------ Parser --------------------------------
static void tmtl_write(const unsigned char*buf,size_t len){
    size_t i=0; stats.total_bytes=len;
    while(i<len){
        unsigned char b=buf[i];

        // ESC [
        if(b==0x1B && i+1<len && buf[i+1]=='['){
            i+=2;
            int private=0;
            if(i<len && buf[i]=='?'){ private=1; i++; }

            int params[32]; int pc=0,cur=0,have=0;
            while(i<len){
                unsigned char ch=buf[i++];
                if(ch>='0'&&ch<='9'){ cur=cur*10+(ch-'0'); have=1; continue; }
                if(ch==';'){ if(pc<32) params[pc++]=have?cur:0; cur=0; have=0; continue; }
                if(pc<32) params[pc++]=have?cur:0;

                if(private && (ch=='h'||ch=='l')){
                    // DEC Private (např. ?25h/l kurzor) – ignorovat
                    break;
                }
                if(ch=='m') stats.sgr_count++;
                csi_apply((char)ch, params, pc);
                break;
            }
            stats.esc_seq++;
            continue;
        }

        // CR/LF/TAB/BS
        if(b=='\r'){ cur_c=0; i++; continue; }
        if(b=='\n'){ cur_c=0; cur_r++; if(cur_r>=ROWS) cur_r=ROWS-1; i++; continue; }
        if(b=='\t'){ int nxt=((cur_c/8)+1)*8; if(nxt>=COLS) nxt=COLS-1; cur_c=nxt; i++; continue; }
        if(b=='\b'){ if(cur_c>0) cur_c--; i++; continue; }

        // UTF-8 → cp
        size_t used=0; int cp=utf8_decode(buf+i,len-i,&used);
        if(cp<0){ break; }
        i+=used;

        // Normalizace CP437 „latin“
        cp = (int)map_legacy_box((uint16_t)cp);

        // Vykreslit
        if(cp>=0x2500 && cp<=0x257F){ put_cp((uint16_t)cp); stats.chars_box++; continue; }
        if(cp==0x2591||cp==0x2592||cp==0x2593){ put_cp((uint16_t)cp); stats.chars_shade++; continue; }
        if(cp>=32 && cp<=126){ put_cp((uint16_t)cp); stats.chars_ascii++; continue; }
        // ostatní ignoruj
    }
}

// --------------------------------- MAIN -------------------------------
int _init(void){
    printf("[INFO] fbterm_microprint v2 start\n"); fflush(stdout);

    int fb_fd=open(FB_DEVICE,O_RDWR);
    if(fb_fd<0){perror("open fb"); return 1;}
    struct fb_var_screeninfo vinfo; struct fb_fix_screeninfo finfo;
    if(ioctl(fb_fd,FBIOGET_VSCREENINFO,&vinfo)<0){perror("FBIOGET_VSCREENINFO"); close(fb_fd); return 1;}
    if(ioctl(fb_fd,FBIOGET_FSCREENINFO,&finfo)<0){perror("FBIOGET_FSCREENINFO"); close(fb_fd); return 1;}

    g_xres=vinfo.xres; g_yres=vinfo.yres;
    int bpp=vinfo.bits_per_pixel/8; if(!bpp) bpp=2;
    g_pitch = finfo.line_length / bpp;

    size_t fbsize=finfo.smem_len;
    g_fb=mmap(NULL,fbsize,PROT_READ|PROT_WRITE,MAP_SHARED,fb_fd,0);
    if(g_fb==MAP_FAILED){perror("mmap fb"); close(fb_fd); return 1;}

    fb_clear(C565(0,0,0));
    set_default_colors();
    screen_reset();

    int fd=open(INPUT_FILE,O_RDONLY);
    if(fd<0){ fprintf(stderr,"[ERR] %s: %s\n", INPUT_FILE, strerror(errno)); munmap(g_fb,fbsize); close(fb_fd); return 1; }
    static unsigned char *inbuf;
    static unsigned char _buf[MAX_INPUT];
    inbuf=_buf;
    ssize_t n=read(fd,inbuf,MAX_INPUT); close(fd);
    if(n<=0){ fprintf(stderr,"[ERR] %s: empty\n", INPUT_FILE); munmap(g_fb,fbsize); close(fb_fd); return 1; }
    printf("[INFO] Načteno %ld bajtů z %s\n",(long)n, INPUT_FILE); fflush(stdout);

    tmtl_write(inbuf,(size_t)n);
    flush_dirty();

    printf("[INFO] Hotovo, čekám 5s…\n"); fflush(stdout);
    usleep(5000000);

    printf("\n[DEBUG SUMMARY]\n==============================\n");
    printf("  Bytes processed : %lu\n", stats.total_bytes);
    printf("  ESC sequences   : %lu (SGR: %lu)\n", stats.esc_seq, stats.sgr_count);
    printf("  ASCII printed   : %lu\n", stats.chars_ascii);
    printf("  Box-drawing     : %lu\n", stats.chars_box);
    printf("  Shades (░▒▓)    : %lu\n", stats.chars_shade);
    printf("------------------------------\n");
    printf("  Total printable : %lu\n", stats.chars_ascii + stats.chars_box + stats.chars_shade);
    printf("==============================\n\n"); fflush(stdout);

    munmap(g_fb,fbsize); close(fb_fd);
    printf("[INFO] Konec.\n"); fflush(stdout);
    return 0;
}

