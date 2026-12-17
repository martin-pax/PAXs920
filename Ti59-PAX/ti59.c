// ti59.c — PAX S920 frontend pro kalkulacku Texas Instruments TI-59 / TI-58C / TI-58.
// Jadro: Calc-U-59 (tinue/Calc-U, GPL-3.0) - emulace procesoru TMC0501 na urovni cyklu, puvodni firmware TI
// (tinue/TI-59-ROM), API v ti59_glue.cpp. Tento soubor je take GPL-3.0.
//   _init() = vstupni bod (vola Loader), /dev/fb 320x240 RGB565 kreslene na vysku (240x320).
// Ovladani: dotyk = klavesnice TI-59 (nad klavesou funkce 2nd), pinpad 0-9 cislice, zelena =, zluta R/S,
//   alpha 2nd, F CLR, cervene X menu (model, modul, reset, vymazani pameti, konec).
// Pamet programu a registru se uklada pri odchodu do /data/app/MAINAPP/ti59/<model>.ram a pri startu se vrati.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <linux/input.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <signal.h>
#include <link.h>
#include "../font8x8_basic.h"

int  ti_init(int variant, int module);
long ti_rate(void);
void ti_reset(int keep_memory);
int  ti_key_ready(void);
void ti_run(long ticks);
void ti_key(int row, int col, int down);
void ti_display(unsigned char seg[12], unsigned char dp[12], unsigned char bright[12]);
void ti_ram_get(unsigned char *buf, int *part);
void ti_ram_restore(const unsigned char *buf, int part);
void ti_printer(int on);
void ti_printer_trace(int on);
int  ti_printer_take(unsigned char codes[20]);
extern const unsigned char ti_prn_font[64][7];
extern const int ti_nmod;
extern const char *const ti_mod_id[], *const ti_mod_name[];

#define TI_VERSION "v0.01"
#define APP_DIR "/data/app/MAINAPP"
#define TI_DIR  APP_DIR "/ti59"
#define CFG     TI_DIR "/ti59.cfg"
#define LOG     APP_DIR "/ti59.log"
#define FB_W 320
#define FB_H 240
#define VW 240                       // virtualni obrazovka na vysku
#define VH 320
#define SC_1 2
#define SC_9 10
#define SC_0 11
#define SC_YEL 14
#define SC_ENTER 28
#define SC_ALPHA 69
#define SC_FUNC 102
#define SC_ESC 223

typedef uint16_t color_t;
static color_t *g_fb, g_cv[VW * VH];
static inline color_t RGB(int r, int g, int b){ return (color_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
static inline void FL(void){ fflush(stdout); }
static long now_ms(void){ static time_t base; struct timeval t; gettimeofday(&t, NULL); if (!base) base = t.tv_sec; return (long)(t.tv_sec - base) * 1000L + t.tv_usec / 1000; }

// na vysku: virtualni (vx, vy) -> fb (319 - vy, vx); dotyk fb (fx, fy) -> (fy, 319 - fx) (jako zx/winamp)
static void present_rect(int x0, int y0, int w, int h){
    if (!g_fb) return;
    for (int vy = y0; vy < y0 + h; vy++){
        const color_t *s = g_cv + vy * VW + x0;
        color_t *d = g_fb + x0 * FB_W + (FB_W - 1 - vy);
        for (int x = 0; x < w; x++, d += FB_W) *d = s[x];
    }
}
static void present(void){ present_rect(0, 0, VW, VH); }
static void fill(int x0, int y0, int w, int h, color_t c){
    for (int y = y0; y < y0 + h; y++) if (y >= 0 && y < VH) for (int x = x0; x < x0 + w; x++) if (x >= 0 && x < VW) g_cv[y * VW + x] = c;
}
static void text(int x, int y, const char *s, color_t c){
    for (; *s; s++, x += 8){
        unsigned ch = (unsigned char)*s; if (ch < 32 || ch > 127) ch = '?';
        const uint8_t *g = font8x8_basic[ch - 32];
        for (int r = 0; r < 8; r++) for (int b = 0; b < 8; b++) if (g[r] & (1 << b)){
            int px = x + b, py = y + r; if (px >= 0 && px < VW && py >= 0 && py < VH) g_cv[py * VW + px] = c;
        }
    }
}
static void text_c(int cx, int y, const char *s, color_t c){ text(cx - (int)strlen(s) * 4, y, s, c); }

// ================= konfigurace a pamet =================
static int g_model = 0, g_module = 0;          // model 0 TI-59, 1 TI-58C, 2 TI-58; modul -1 = zadny
static int g_printer = 0, g_trace = 0;         // tiskarna PC-100C pripojena, prepinac TRACE
static const char *MODEL_NAME[3] = { "TI-59", "TI-58C", "TI-58" };
static const int MODEL_VARIANT[3] = { 0, 2, 1 };   // ti_init: 0 TI-59, 1 TI-58, 2 TI-58C
static void cfg_load(void){
    FILE *f = fopen(CFG, "r"); if (!f) return;
    int a, b, c = 0, d = 0;
    if (fscanf(f, "%d %d %d %d", &a, &b, &c, &d) >= 2){ if (a >= 0 && a < 3) g_model = a; if (b >= -1 && b < ti_nmod) g_module = b; g_printer = c != 0; g_trace = d != 0; }
    fclose(f);
}
static void cfg_save(void){ FILE *f = fopen(CFG, "w"); if (f){ fprintf(f, "%d %d %d %d\n", g_model, g_module, g_printer, g_trace); fclose(f); } }
static void ram_path(char *p, int n){ snprintf(p, n, TI_DIR "/%s.ram", MODEL_NAME[g_model]); }
static void ram_save(void){
    unsigned char buf[1920]; int part = 0; ti_ram_get(buf, &part);
    char p[128]; ram_path(p, sizeof p);
    FILE *f = fopen(p, "wb"); if (!f) return;
    fwrite(buf, 1, sizeof buf, f); fwrite(&part, sizeof part, 1, f); fclose(f);
    printf("[TI] pamet ulozena %s (deleni %d)\n", p, part); FL();
}
static void machine_start(void){
    ti_printer(g_printer);                        // pred ti_init: zapoji se spolu s modulem
    ti_init(MODEL_VARIANT[g_model], g_module);
    ti_printer_trace(g_trace);
    char p[128]; ram_path(p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (f){
        unsigned char buf[1920]; int part = 0;
        if (fread(buf, 1, sizeof buf, f) == sizeof buf && fread(&part, sizeof part, 1, f) == 1) ti_ram_restore(buf, part);
        fclose(f);
    }
    printf("[TI] %s, modul %s\n", MODEL_NAME[g_model], g_module >= 0 ? ti_mod_id[g_module] : "-"); FL();
}

// ================= displej (LED) =================
#define DISP_H 58
static unsigned char g_seg[12], g_dp[12], g_br[12];
static void led_digit(int x, int y, int seg, int dp, int br){
    int on = br > 20;
    color_t c = on ? RGB(255, 40 + br / 8, 30) : RGB(40, 6, 6), off = RGB(40, 6, 6);
    const int w = 12, h = 26, t = 3, sl = 2;           // sirka, vyska, tloustka, sklon (kurziva)
    int m = y + h / 2;
#define SEG(b) ((on && (seg & (1 << (b)))) ? c : off)
    fill(x + t + sl, y, w - 2 * t, t, SEG(0));                     // A
    fill(x + w - t + sl, y + t, t, h / 2 - t - 1, SEG(1));         // B
    fill(x + w - t, m + 1, t, h / 2 - t - 1, SEG(2));              // C
    fill(x + t, y + h - t, w - 2 * t, t, SEG(3));                  // D
    fill(x, m + 1, t, h / 2 - t - 1, SEG(4));                      // E
    fill(x + sl, y + t, t, h / 2 - t - 1, SEG(5));                 // F
    fill(x + t + 1, m - 1, w - 2 * t, t, SEG(6));                  // G
#undef SEG
    fill(x + w + 2, y + h - t, 3, 3, (on && dp) ? c : off);        // DP
}
static int g_2nd_shown;                       // jen pro popisky: posledni stisk byl 2nd
static void draw_display(void){
    fill(0, 0, VW, DISP_H, RGB(12, 10, 10));
    fill(4, 6, VW - 8, 38, RGB(28, 0, 0));
    for (int i = 0; i < 12; i++) led_digit(VW - 22 - i * 19, 12, g_seg[i], g_dp[i], g_br[i]);
    char st[48]; snprintf(st, sizeof st, "%s %s", MODEL_NAME[g_model], g_module >= 0 ? ti_mod_id[g_module] : "");
    text(6, 48, st, RGB(150, 140, 120));
    if (g_printer) text(VW - 110, 48, g_trace ? "PRN TRC" : "PRN", RGB(120, 200, 255));
    if (g_2nd_shown) text(VW - 38, 48, "2nd", RGB(240, 200, 60));
}

// ================= klavesnice =================
#define KB_Y 62
#define ROW_H 28
#define COL_W 48
static const char *CAP[9][5] = {
    {"A", "B", "C", "D", "E"}, {"2nd", "INV", "lnx", "CE", "CLR"}, {"LRN", "x<>t", "x^2", "Vx", "1/x"},
    {"SST", "STO", "RCL", "SUM", "y^x"}, {"BST", "EE", "(", ")", "/"}, {"GTO", "7", "8", "9", "x"},
    {"SBR", "4", "5", "6", "-"}, {"RST", "1", "2", "3", "+"}, {"R/S", "0", ".", "+/-", "="} };
static const char *LEG[9][5] = {
    {"A'", "B'", "C'", "D'", "E'"}, {"", "", "log", "CP", ""}, {"Pgm", "P>R", "sin", "cos", "tan"},
    {"Ins", "CMs", "Exc", "Prd", "Ind"}, {"Del", "Eng", "Fix", "Int", "|x|"}, {"Pause", "x=t", "Nop", "Op", "Deg"},
    {"Lbl", "x>=t", "S+", "x~", "Rad"}, {"Stflg", "Ifflg", "D.MS", "pi", "Grad"}, {"Write", "Dsz", "Adv", "Prt", "List"} };
// barva klavesy: 0 hneda, 1 kremova (cislice), 2 zluta
static int cap_scheme(int r, int c){
    if ((r == 1 && (c == 0 || c == 4)) || (r >= 4 && c == 4)) return 2;
    if (r >= 5 && c >= 1 && c <= 3) return 1;
    return 0;
}
static int g_down_r = -1, g_down_c = -1;
static void draw_keys(void){
    fill(0, KB_Y - 4, VW, VH - KB_Y + 4, RGB(46, 34, 26));
    for (int r = 0; r < 9; r++) for (int c = 0; c < 5; c++){
        int x = c * COL_W, y = KB_Y + r * ROW_H;
        int sch = cap_scheme(r, c), down = (r == g_down_r && c == g_down_c);
        color_t face = sch == 2 ? RGB(214, 170, 60) : sch == 1 ? RGB(222, 212, 186) : RGB(86, 56, 40);
        color_t lab = sch == 0 ? RGB(236, 226, 200) : RGB(30, 24, 20);
        if (down) face = RGB(255, 120, 60);
        const char *leg = LEG[r][c];
        if (leg[0]) text_c(x + COL_W / 2, y + 1, leg, g_2nd_shown ? RGB(255, 220, 80) : RGB(200, 180, 150));
        fill(x + 4, y + 10, COL_W - 8, ROW_H - 12, face);
        text_c(x + COL_W / 2, y + 14, CAP[r][c], lab);
    }
}
static int key_hit(int vx, int vy, int *r, int *c){
    if (vy < KB_Y) return 0;
    *r = (vy - KB_Y) / ROW_H; *c = vx / COL_W;
    return *r >= 0 && *r < 9 && *c >= 0 && *c < 5;
}

// ================= vstupy =================
static int g_kfd = -1, g_tfd = -1;
static int g_tx, g_ty, g_tdown, g_tprev;
static int g_hold_r = -1, g_hold_c = -1, g_hold_min = 0, g_hold_rel = 0;   // klavesa drzena v kalkulacce
static void calc_press(int r, int c){            // r, c od 0
    if (g_hold_r >= 0) ti_key(g_hold_r + 1, g_hold_c + 1, 0);
    g_hold_r = r; g_hold_c = c; g_hold_min = 4; g_hold_rel = 0;     // min. 4 snimky (80 ms), firmware klavesy vzorkuje
    ti_key(r + 1, c + 1, 1);
    g_2nd_shown = (r == 1 && c == 0) ? !g_2nd_shown : 0;
    g_down_r = r; g_down_c = c;
}
static void calc_release(void){ g_hold_rel = 1; }
static void calc_tick(void){
    if (g_hold_r < 0) return;
    if (g_hold_min > 0) g_hold_min--;
    if (g_hold_rel && !g_hold_min){ ti_key(g_hold_r + 1, g_hold_c + 1, 0); g_hold_r = g_hold_c = -1; g_down_r = g_down_c = -1; }
}
// pinpad -> klavesa TI (radek, sloupec od 0)
static int pad_map(int code, int *r, int *c){
    static const int DIG[10][2] = { {8,1}, {7,1}, {7,2}, {7,3}, {6,1}, {6,2}, {6,3}, {5,1}, {5,2}, {5,3} };
    if (code >= SC_1 && code <= SC_9){ int d = code - SC_1 + 1; *r = DIG[d][0]; *c = DIG[d][1]; return 1; }
    switch (code){
        case SC_0: *r = 8; *c = 1; return 1;
        case SC_ENTER: *r = 8; *c = 4; return 1;      // =
        case SC_YEL: *r = 8; *c = 0; return 1;        // R/S
        case SC_ALPHA: *r = 1; *c = 0; return 1;      // 2nd
        case SC_FUNC: *r = 1; *c = 4; return 1;       // CLR
    }
    return 0;
}
enum { IN_NONE, IN_MENU };
static int input_pump(int menu, int *nav, int *tap_y){
    struct input_event ev[16]; int n, res = IN_NONE;
    if (g_kfd >= 0) while ((n = read(g_kfd, ev, sizeof ev)) >= (int)sizeof ev[0])
        for (int i = 0; i < n / (int)sizeof ev[0]; i++){
            if (ev[i].type != EV_KEY || ev[i].value == 2) continue;
            int code = ev[i].code, v = ev[i].value;
            if (menu){ if (v == 1 && nav) *nav = code; continue; }
            if (code == SC_ESC){ if (v) res = IN_MENU; continue; }
            int r, c;
            if (pad_map(code, &r, &c)){ if (v) calc_press(r, c); else calc_release(); }
        }
    if (g_tfd >= 0) while ((n = read(g_tfd, ev, sizeof ev)) >= (int)sizeof ev[0])
        for (int i = 0; i < n / (int)sizeof ev[0]; i++){
            if (ev[i].type == EV_ABS){
                if (ev[i].code == ABS_X || ev[i].code == ABS_MT_POSITION_X) g_tx = ev[i].value;
                if (ev[i].code == ABS_Y || ev[i].code == ABS_MT_POSITION_Y) g_ty = ev[i].value;
            } else if (ev[i].type == EV_KEY && ev[i].code == BTN_TOUCH) g_tdown = ev[i].value ? 1 : 0;
            else if (ev[i].type == EV_SYN && ev[i].code == SYN_REPORT){
                int vx = g_ty, vy = FB_W - 1 - g_tx;               // fb -> na vysku
                if (g_tdown && !g_tprev){
                    if (menu){ if (tap_y) *tap_y = vy; }
                    else { int r, c; if (key_hit(vx, vy, &r, &c)) calc_press(r, c); else if (vy < DISP_H) res = IN_MENU; }
                }
                if (!g_tdown && g_tprev && !menu) calc_release();
                g_tprev = g_tdown;
            }
        }
    return res;
}
static void input_flush(void){
    struct input_event ev[16];
    for (int t = 0; t < 30; t++){ int got = 0; if (g_kfd >= 0) while (read(g_kfd, ev, sizeof ev) > 0) got = 1; if (g_tfd >= 0) while (read(g_tfd, ev, sizeof ev) > 0) got = 1; if (!got) break; usleep(10000); }
    g_tdown = g_tprev = 0;
}

// ================= tisk na termotiskarnu PAXu =================
// Radek PC-100C: 20 znaku 5x7 bodu -> bod 3x3 px, znak 19 px, 20 znaku = 380 z 384 bodu; radek 30 bodu, posun 21.
// Protokol /dev/printer jako AI/zx (tisk obrazovky): 0x04 0x00 + radky po 48 B (384 bodu, MSB vlevo).
#ifndef TI_HOST
#define PRINTER_PATH "/dev/printer"
#define PRN_OFLAGS O_WRONLY
#else
#define PRINTER_PATH "ti_printer.bin"
#define PRN_OFLAGS (O_WRONLY | O_CREAT | O_APPEND)
#endif
#define PRN_W 48
#define PRN_MAXROWS 1200
static uint8_t g_prows[PRN_MAXROWS][PRN_W];
static int g_nprows;
static long g_prn_last;
static void prn_flush(void){
    if (!g_nprows) return;
    size_t sz = 2 + (size_t)g_nprows * PRN_W;
    uint8_t *b = malloc(sz);
    if (b){
        b[0] = 0x04; b[1] = 0x00; memcpy(b + 2, g_prows, (size_t)g_nprows * PRN_W);
        int fd = open(PRINTER_PATH, PRN_OFLAGS, 0644), ok = 0;
        if (fd >= 0){ ok = write(fd, b, sz) == (int)sz; fsync(fd); close(fd); } else perror("[PRN] open");
        printf("[PRN] %d radku bodu -> %s\n", g_nprows, ok ? "OK" : "CHYBA"); FL();
        free(b);
    }
    g_nprows = 0;
}
static void prn_blank(int rows){ while (rows-- > 0 && g_nprows < PRN_MAXROWS) memset(g_prows[g_nprows++], 0, PRN_W); }
static void prn_line(const unsigned char codes[20]){
    if (g_nprows + 30 > PRN_MAXROWS) prn_flush();
    for (int r = 0; r < 7; r++){
        uint8_t row[PRN_W]; memset(row, 0, sizeof row);
        for (int k = 0; k < 20; k++){
            uint8_t g = ti_prn_font[codes[k] & 63][r];
            for (int c = 0; c < 5; c++) if (g & (0x10 >> c))
                for (int dx = 0; dx < 3; dx++){ int x = 2 + k * 19 + c * 3 + dx; row[x >> 3] |= 0x80 >> (x & 7); }
        }
        for (int dy = 0; dy < 3; dy++) memcpy(g_prows[g_nprows++], row, PRN_W);
    }
    prn_blank(9);
}
// volat kazdy snimek: vyzvednout radky z tiskarny, po 0,4 s klidu poslat davku
static void prn_poll(void){
    unsigned char codes[20]; int t, any = 0;
    while ((t = ti_printer_take(codes))){
        if (t == 1) prn_line(codes); else { if (g_nprows + 21 > PRN_MAXROWS) prn_flush(); prn_blank(21); }
        any = 1;
    }
    long now = now_ms();
    if (any) g_prn_last = now;
    else if (g_nprows && now - g_prn_last > 400) prn_flush();
}

// ================= menu =================
static int menu(void){            // 1 = pokracovat, 0 = konec
    static int cur = 0;
    if (g_hold_r >= 0){ ti_key(g_hold_r + 1, g_hold_c + 1, 0); g_hold_r = -1; g_down_r = -1; }
    input_flush();
    for (;;){
        char m1[48], m2[64];
        snprintf(m1, sizeof m1, "Model: < %s >", MODEL_NAME[g_model]);
        snprintf(m2, sizeof m2, "Modul: < %s >", g_module >= 0 ? ti_mod_name[g_module] : "zadny");
        char m3[40], m4[40];
        snprintf(m3, sizeof m3, "Tiskarna PC-100C: < %s >", g_printer ? "ZAP" : "VYP");
        snprintf(m4, sizeof m4, "TRACE: < %s >", g_trace ? "ZAP" : "VYP");
        const char *rows[] = { "Pokracovat", m1, m2, m3, m4, "Reset (pamet zustane)", "Vymazat pamet", "Konec" };
        const int N = 8;
        fill(0, 0, VW, VH, RGB(0, 0, 0));
        fill(0, 0, VW, 14, RGB(90, 30, 20)); text(4, 3, "TI-59 " TI_VERSION, RGB(255, 230, 120));
        for (int i = 0; i < N; i++){
            int y = 24 + i * 22;
            if (i == cur) fill(0, y - 3, VW, 16, RGB(70, 50, 40));
            text(8, y, rows[i], i == cur ? RGB(255, 230, 120) : RGB(220, 220, 220));
        }
        const char *help[] = { "2/8 vyber, 4/6 zmena", "5/zelena potvrdit, X zpet", "", "Hra: 0-9, zel =, zluta R/S",
                               "alpha 2nd, F CLR, X menu", "dotyk = klavesnice TI-59", "", "Jadro: Calc-U-59 (GPL-3.0)" };
        for (int i = 0; i < 8; i++) text(4, 212 + i * 12, help[i], RGB(150, 150, 150));
        present();
        int nav = 0, tap = -1, lr = 0;
        for (;;){ input_pump(1, &nav, &tap); if (nav || tap >= 0) break; usleep(20000); }
        if (tap >= 0){ int r = (tap - 21) / 22; if (r >= 0 && r < N) { cur = r; nav = SC_ENTER; } else continue; }
        if (nav == SC_ESC){ input_flush(); return 1; }
        if (nav == SC_1 + 1) { cur = (cur + N - 1) % N; continue; }      // 2
        if (nav == SC_1 + 7) { cur = (cur + 1) % N; continue; }          // 8
        if (nav == SC_1 + 3) lr = -1;                                    // 4
        else if (nav == SC_1 + 5) lr = 1;                                // 6
        else if (nav != SC_ENTER && nav != SC_1 + 4) continue;           // 5 / zelena
        if (cur == 0){ input_flush(); return 1; }
        if (cur == 1){ ram_save(); g_model = (g_model + (lr < 0 ? 2 : 1)) % 3; cfg_save(); machine_start(); continue; }
        if (cur == 2){
            ram_save();
            g_module += lr < 0 ? -1 : 1;
            if (g_module >= ti_nmod) g_module = -1; if (g_module < -1) g_module = ti_nmod - 1;
            cfg_save(); machine_start(); continue;
        }
        if (cur == 3){ g_printer = !g_printer; ti_printer(g_printer); ti_printer_trace(g_trace); cfg_save(); continue; }
        if (cur == 4){ g_trace = !g_trace; ti_printer_trace(g_trace); cfg_save(); continue; }
        if (cur == 5){ ti_reset(1); input_flush(); return 1; }
        if (cur == 6){
            char p[128]; ram_path(p, sizeof p); unlink(p);
            ti_init(MODEL_VARIANT[g_model], g_module);                  // bez obnovy = cista pamet
            ti_printer_trace(g_trace);
            input_flush(); return 1;
        }
        if (cur == 7) return 0;
    }
}

// ================= C++ konstruktory =================
// Loader vola DT_INIT (= _init) a ne .init_array -> konstruktory staticke libstdc++ zavolame sami (jako AI/zx/zx.c).
static void noop_ctor(void){}
static int run_ctors_cb(struct dl_phdr_info *info, size_t size, void *me){
    (void)size;
    uintptr_t base = info->dlpi_addr, addr = (uintptr_t)me;
    const ElfW(Phdr) *dyn = NULL; int mine = 0;
    for (int i = 0; i < info->dlpi_phnum; i++){
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type == PT_LOAD && addr >= base + ph->p_vaddr && addr < base + ph->p_vaddr + ph->p_memsz) mine = 1;
        if (ph->p_type == PT_DYNAMIC) dyn = ph;
    }
    if (!mine || !dyn) return 0;
    uintptr_t arr = 0; size_t sz = 0;
    for (const ElfW(Dyn) *d = (const ElfW(Dyn)*)(base + dyn->p_vaddr); d->d_tag != DT_NULL; d++){
        if (d->d_tag == DT_INIT_ARRAY) arr = d->d_un.d_ptr;
        if (d->d_tag == DT_INIT_ARRAYSZ) sz = d->d_un.d_val;
    }
    if (!arr) return 1;
    if (arr < base) arr += base;
    void (**fn)(void) = (void (**)(void))arr;
    size_t n = sz / sizeof(*fn);
    printf("[INIT] volam %u C++ konstruktoru\n", (unsigned)n); FL();
    for (size_t i = 0; i < n; i++) if (fn[i] && fn[i] != noop_ctor && (uintptr_t)fn[i] != (uintptr_t)-1) fn[i]();
    uintptr_t pg = arr & ~(uintptr_t)4095, end = (arr + sz + 4095) & ~(uintptr_t)4095;
    if (mprotect((void*)pg, end - pg, PROT_READ | PROT_WRITE) == 0){
        for (size_t i = 0; i < n; i++) fn[i] = noop_ctor;
        mprotect((void*)pg, end - pg, PROT_READ);
    }
    return 1;
}
static void run_cxx_ctors(void){ static int done = 0; if (done) return; done = 1; dl_iterate_phdr(run_ctors_cb, (void*)run_cxx_ctors); }

// ================= hlavni smycka =================
static void log_open(void){
    int fd = open(LOG, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0){ dup2(fd, 1); dup2(fd, 2); close(fd); setvbuf(stdout, NULL, _IOLBF, 0); }
}
static void run(void){
    long t_next = now_ms(), t_stat = t_next; int frames = 0;
    unsigned char prev[36] = {0};
    int full = 1;
    for (;;){
        if (input_pump(0, NULL, NULL) == IN_MENU){ if (!menu()) break; full = 1; t_next = now_ms(); }
        ti_run(ti_rate() / 50);
        calc_tick();
        ti_display(g_seg, g_dp, g_br);
        prn_poll();
        unsigned char cur[36]; memcpy(cur, g_seg, 12); memcpy(cur + 12, g_dp, 12);
        for (int i = 0; i < 12; i++) cur[24 + i] = g_br[i] > 20;
        static int last_down = -2, last_2nd = -1;
        int dk = g_down_r * 8 + g_down_c;
        if (full){ draw_display(); draw_keys(); present(); full = 0; }
        else {
            if (memcmp(cur, prev, sizeof cur) || last_2nd != g_2nd_shown){ draw_display(); present_rect(0, 0, VW, DISP_H); }
            if (dk != last_down || last_2nd != g_2nd_shown){ draw_keys(); present_rect(0, DISP_H, VW, VH - DISP_H); }
        }
        memcpy(prev, cur, sizeof cur); last_down = dk; last_2nd = g_2nd_shown;
        frames++;
        long t = now_ms();
        if (t - t_stat >= 10000){ printf("[TI] fps %.1f\n", frames * 1000.0 / (t - t_stat)); FL(); t_stat = t; frames = 0; }
        t_next += 20;
        if (t_next > t) usleep((t_next - t) * 1000); else if (t - t_next > 200) t_next = t;
    }
}
#ifndef TI_HOST
void _init(void){
    log_open();
    run_cxx_ctors();
    printf("\n===== PAX TI-59 %s (Calc-U-59 core) =====\n", TI_VERSION); FL();
    int fd = open("/dev/fb", O_RDWR);
    if (fd < 0){ perror("[FB]"); return; }
    g_fb = mmap(0, FB_W * FB_H * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (g_fb == MAP_FAILED){ g_fb = NULL; close(fd); return; }
    g_kfd = open("/dev/keypad", O_RDONLY | O_NONBLOCK);
    g_tfd = open("/dev/tp", O_RDONLY | O_NONBLOCK);
    mkdir(TI_DIR, 0777);
    cfg_load();
    machine_start();
    input_flush();
    run();
    prn_flush();
    ram_save(); cfg_save();
    memset(g_fb, 0, FB_W * FB_H * 2);
    munmap(g_fb, FB_W * FB_H * 2); close(fd);
    if (g_kfd >= 0) close(g_kfd);
    if (g_tfd >= 0) close(g_tfd);
    printf("[TI] konec\n"); FL();
}
int main(void){ _init(); return 0; }
#else
// test na PC: ti_host <model> <modul> "<klavesy r,c;...>" out.ppm
int main(int argc, char **argv){
    static color_t fb[FB_W * FB_H]; g_fb = fb;
    g_model = argc > 1 ? atoi(argv[1]) : 0; g_module = argc > 2 ? atoi(argv[2]) : 0;
    g_printer = getenv("TI_PRN") != NULL; g_trace = getenv("TI_TRACE") != NULL;
    unlink(PRINTER_PATH);
    ti_printer(g_printer);
    ti_init(MODEL_VARIANT[g_model], g_module);
    ti_printer_trace(g_trace);
    for (int i = 0; i < 100; i++){ ti_run(ti_rate() / 50); ti_display(g_seg, g_dp, g_br); }
    const char *k = argc > 3 ? argv[3] : "";
    while (*k){
        int r, c; if (sscanf(k, "%d,%d", &r, &c) != 2) break;
        calc_press(r, c); for (int i = 0; i < 5; i++){ ti_run(ti_rate() / 50); calc_tick(); ti_display(g_seg, g_dp, g_br); prn_poll(); }
        int gap = getenv("TI_GAP") ? atoi(getenv("TI_GAP")) : 8;
        calc_release(); for (int i = 0; i < gap; i++){ ti_run(ti_rate() / 50); calc_tick(); ti_display(g_seg, g_dp, g_br); prn_poll(); }
        k = strchr(k, ';'); if (!k) break; k++;
    }
    int wait = getenv("TI_WAIT") ? atoi(getenv("TI_WAIT")) : 50;
    for (int i = 0; i < wait; i++){ ti_run(ti_rate() / 50); ti_display(g_seg, g_dp, g_br); prn_poll(); }
    prn_flush();
    draw_display(); draw_keys(); present();
    FILE *f = fopen(argc > 4 ? argv[4] : "ti.ppm", "wb"); fprintf(f, "P6\n%d %d\n255\n", FB_W, FB_H);
    for (int i = 0; i < FB_W * FB_H; i++){ color_t c = fb[i]; fputc((c >> 8) & 0xF8, f); fputc((c >> 3) & 0xFC, f); fputc((c << 3) & 0xF8, f); }
    fclose(f); return 0;
}
#endif
