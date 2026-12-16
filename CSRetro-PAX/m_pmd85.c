// m_pmd85.c — Tesla PMD 85 (-1, -2, -2A, -3) pro CS retro 8bit.
// Prevod emulatoru PMD 85 (JS, MIT, viz licence/): pamet + resetove zrcadlo (memory.js), systemovy 8255
// (systempio.js), klavesnice 15 linek (keyboard.js), ROM modul + MEGAmodul (rommodule.js), kazeta 8251
// (tape.js), video 288x256 s atributy (screen.js), beeper 1/4 kHz (sound.js). CPU = i8080.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <linux/input.h>
#include "machine.h"
#include "i8080.h"

#define CLOCK_HZ 2048000
#define FRAME_CYCLES (CLOCK_HZ / 50)
#define W 288
#define H 256

extern const unsigned char pmd_monit1[], pmd_monit2[], pmd_monit2a[], pmd_monit3[];
extern const unsigned char pmd_basic1[], pmd_basic2[], pmd_basic2a[], pmd_basic3[];
extern const unsigned pmd_basic1_len, pmd_basic2_len, pmd_basic2a_len, pmd_basic3_len;

enum { M1, M2, M2A, M3 };
static int model;
static I8080 cpu;
static uint8_t ram[0x10000], rom[0x2000];
static int reset_shadow, pc4, pc5;
static int pio_a, pio_b, pio_c, pio_cwr;
static uint8_t kcol[16]; static int kshst;
static uint8_t *pack; static int pack_size, mod_b, mod_c, mod_cwr, mod_page;
static uint16_t vbuf[W * H];
static char g_status[48];

// ---------------- pamet ----------------
static int pmd_rd(int a){
    if (model == M3){
        if (pc5) return rom[a & 0x1FFF];
        if (pc4 && a >= 0xE000) return rom[a - 0xE000];
        return ram[a];
    }
    if (reset_shadow && a < 0x4000){ int blk = (a >> 12) & 15; return (blk == 0 || blk == 2) ? rom[a & 0xFFF] : 0xFF; }
    if (a < 0x8000 || a >= 0xC000) return ram[a];
    if (model == M2A && !pc4) return ram[a];
    if ((a >= 0x8000 && a < 0x9000) || (a >= 0xA000 && a < 0xB000)) return rom[a & 0xFFF];
    return model == M2A ? ram[a] : 0xFF;
}
static void pmd_wr(int a, int v){
    if (model == M2A || model == M3 || a < 0x8000 || a >= 0xC000) ram[a] = v;
}

// ---------------- kazeta (8251) ----------------
#define HALF_HZ 2400
#define TX_IDLE 0x05
static uint8_t *tdata; static int tlen, tpos, tplaying, tsignal;
static int t_expect, t_rxen, t_armed, t_status_seen, t_status_gap, t_pilot, t_pause, t_level;
static int t_fhalf, t_factive, t_fbyte, t_lphase, t_lcount;
static long t_halfclk;
static void tape_rewind(void){
    tpos = 0; t_armed = 0; t_status_seen = 0; t_status_gap = 65535; t_halfclk = 0;
    t_pilot = t_pause = t_level = 0; t_fhalf = t_factive = t_fbyte = 0; t_lphase = t_lcount = 0;
}
static void tape_reset(void){ t_expect = 1; t_rxen = 0; tape_rewind(); }
static int tape_next(void){ return tpos < tlen ? tdata[tpos++] : -1; }
static void tape_header_byte(int v){
    if (t_lphase == 3){ if (--t_lcount == 0){ t_pause = 1200; t_lphase = 0; } }
    else if (t_lphase == 2){ if (v == 0x55){ if (++t_lcount == 16){ t_lphase = 3; t_lcount = 15; } } else { t_lphase = 0; t_lcount = 0; } }
    else if (t_lphase == 1){
        if (v == 0 && t_lcount < 16) t_lcount++;
        else if (v == 0x55 && t_lcount == 16){ t_lphase = 2; t_lcount = 1; }
        else { t_lphase = 0; t_lcount = v == 0xFF ? 1 : 0; }
    } else if (v == 0xFF){ if (t_lcount < 16) t_lcount++; }
    else if (v == 0 && t_lcount == 16){ t_lphase = 1; t_lcount = 1; }
    else t_lcount = 0;
}
static void tape_next_half(void){
    if (t_pilot){ t_level = t_pilot & 1; t_pilot--; return; }
    if (t_pause){ t_level = t_pause & 1; t_pause--; return; }
    if (!t_factive){
        int b = tape_next();
        if (b < 0){ t_level = 0; return; }
        t_fbyte = b; t_fhalf = 0; t_factive = 1;
    }
    int idx = t_fhalf >> 1;
    int bit = idx == 0 ? 0 : idx <= 8 ? (t_fbyte >> (idx - 1)) & 1 : 1;
    t_level = (t_fhalf & 1) ? bit : (bit ^ 1);
    if (++t_fhalf == 22){ t_factive = 0; tape_header_byte(t_fbyte); }
}
static void tape_advance(int t){
    if (!tsignal || !tplaying) return;
    t_status_gap += t; if (t_status_gap > 65535) t_status_gap = 65535;
    if (!t_armed) return;
    t_halfclk += (long)t * HALF_HZ;
    while (t_halfclk >= CLOCK_HZ){ t_halfclk -= CLOCK_HZ; tape_next_half(); }
}
static int tape_read(int port){
    if (!(port & 1)){
        if (t_rxen && tplaying){ int b = tape_next(); if (b >= 0) return b; }
        return 0xFF;
    }
    if (tsignal && tplaying && !t_rxen){
        if (!t_armed && t_status_seen && t_status_gap < 64){ t_armed = 1; t_pilot = 7200; t_halfclk = 0; }
        t_status_seen = 1; t_status_gap = 0;
        return TX_IDLE | (t_level ? 0x80 : 0);
    }
    return TX_IDLE | (t_rxen && tplaying && tpos < tlen ? 0x02 : 0);
}
static void tape_write(int port, int v){
    if (!(port & 1)) return;
    if (t_expect) t_expect = 0;
    else if (v & 0x40){ t_expect = 1; t_rxen = 0; }
    else t_rxen = (v & 4) != 0;
}

// ---------------- 8255 + zvuk ----------------
#define SND_EV 4096
static int snd_ev_t[SND_EV], snd_ev_b[SND_EV], snd_nev, snd_bits;
static uint32_t frame_base;     // cpu.cycles na zacatku snimku
static void sync_paging(void){
    int hi_in = (pio_cwr & 0x08) != 0;
    pc4 = hi_in || (pio_c & 0x10); pc5 = hi_in || (pio_c & 0x20);
}
static void pio_write(int reg, int v){
    reset_shadow = 0;
    switch (reg & 3){
        case 0: pio_a = v; break;
        case 1: pio_b = v; break;
        case 2: pio_c = v; break;
        case 3:
            if (v & 0x80){ pio_cwr = v; pio_a = pio_b = pio_c = 0; }
            else { int bit = (v >> 1) & 7; if (v & 1) pio_c |= 1 << bit; else pio_c &= ~(1 << bit); }
            break;
    }
    sync_paging();
    int sb = pio_c & 7;
    if (sb != snd_bits){
        snd_bits = sb;
        if (snd_nev < SND_EV){ snd_ev_t[snd_nev] = cpu.cycles - frame_base; snd_ev_b[snd_nev] = sb; snd_nev++; }
    }
}
static int pio_read(int reg){
    switch (reg & 3){
        case 0: return pio_a;
        case 1: return ((~kcol[pio_a & 15]) & 0x1F) | ((~kshst) & 0x60);
        case 2: return pio_c;
        default: return pio_cwr;
    }
}
static int mod_read(int reg){
    switch (reg & 3){
        case 0: { int a = mod_b | (mod_c << 8); if (a & 0x8000) return 0xFF;
                  long ph = (long)mod_page * 0x8000 + a; return pack && ph < pack_size ? pack[ph] : 0xFF; }
        case 1: return mod_b;
        case 2: return mod_c;
        default: return mod_cwr;
    }
}
static int pmd_in(int p){
    if ((p & 0xFC) == 0xF4) return pio_read(p & 3);
    if ((p & 0xFC) == 0xF8) return mod_read(p & 3);
    if ((p & 0xFE) == 0x1E) return tape_read(p);
    return 0xFF;
}
static void pmd_out(int p, int v){
    if ((p & 0xFC) == 0xF4){ pio_write(p & 3, v); return; }
    if ((p & 0xFC) == 0xF8){ switch (p & 3){ case 1: mod_b = v; break; case 2: mod_c = v; break; case 3: mod_cwr = v; break; } return; }
    if (p == 0x6F){ mod_page = v & 0xFF; return; }
    if ((p & 0xFE) == 0x1E) tape_write(p, v);
}

// ---------------- media ----------------
static void module_set(const uint8_t *b, int n){
    int size = n <= 0x8000 ? 0x8000 : (n + 0x7FFF) & ~0x7FFF;
    uint8_t *p = malloc(size);
    if (!p) return;
    memset(p, 0xFF, size); memcpy(p, b, n);
    free(pack); pack = p; pack_size = size; mod_page = 0;
}
static int tape_set(const uint8_t *b, int n, int ptp){
    uint8_t *d = malloc(n > 0 ? n : 1);
    if (!d) return 0;
    int len = 0;
    if (ptp){                                        // .ptp: bloky s 2B delkou (LE)
        int pos = 0;
        while (pos + 2 <= n){
            int l = b[pos] | (b[pos + 1] << 8); pos += 2;
            if (l <= 0 || pos + l > n) break;
            memcpy(d + len, b + pos, l); len += l; pos += l;
        }
    } else { memcpy(d, b, n); len = n; }
    free(tdata); tdata = d; tlen = len; tplaying = 1; tape_rewind();
    snprintf(g_status, sizeof(g_status), "Kazeta %d B: MGLD xx", len);
    return 1;
}
extern const unsigned char pmd_demo[]; extern const unsigned pmd_demo_len;
static int ends_with(const char *s, const char *e){ size_t a = strlen(s), b = strlen(e); return a >= b && !strcasecmp(s + a - b, e); }
static int pmd_media(const char *path){
    if (!strcmp(path, ":demo")) return tape_set(pmd_demo, pmd_demo_len, 0);
    static uint8_t buf[1 << 20];
    int n = cr_load_file(path, buf, sizeof(buf));
    if (n <= 0) return 0;
    if (ends_with(path, ".rmm") || ends_with(path, ".rom") || ends_with(path, ".mrm")){ module_set(buf, n); snprintf(g_status, sizeof(g_status), "Modul %d KB", n >> 10); return 1; }
    return tape_set(buf, n, ends_with(path, ".ptp"));
}

// ---------------- stroj ----------------
static void pmd_reset(void){
    reset_shadow = 1; pc4 = pc5 = 1;
    pio_a = pio_b = pio_c = 0xFF; pio_cwr = 0x9B; sync_paging();
    memset(kcol, 0, sizeof(kcol)); kshst = 0;
    static const I80Bus bus = { pmd_rd, pmd_wr, pmd_in, pmd_out };
    cpu.bus = &bus; cpu.video_wait = 1; i80_reset(&cpu);
    tsignal = model != M1; tape_reset();
    mod_page = 0;
    snd_nev = 0; snd_bits = pio_c & 7;
}
static void pmd_start(int opt, const char *media){
    model = opt & 3;
    memset(ram, 0, sizeof(ram)); memset(rom, 0xFF, sizeof(rom));
    static const unsigned char *MON[4] = { pmd_monit1, pmd_monit2, pmd_monit2a, pmd_monit3 };
    memcpy(rom, MON[model], model == M3 ? 0x2000 : 0x1000);
    switch (model){
        case M1: module_set(pmd_basic1, pmd_basic1_len); break;
        case M2: module_set(pmd_basic2, pmd_basic2_len); break;
        case M2A: module_set(pmd_basic2a, pmd_basic2a_len); break;
        default: module_set(pmd_basic3, pmd_basic3_len); break;
    }
    free(tdata); tdata = NULL; tlen = 0; tplaying = 0;
    snprintf(g_status, sizeof(g_status), model == M1 ? "BASIC: napis BASIC G + EOL" : "");
    pmd_reset();
    if (media) pmd_media(media);
}
static void pmd_frame(void){
    frame_base = cpu.cycles;
    snd_nev = 0;
    int done = 0;
    while (done < FRAME_CYCLES){ int t = i80_step(&cpu); tape_advance(t); done += t; }
    // video: 256 mikroradku po 64 B, 48 viditelnych, bit 0 vlevo; atribut = bity 6-7
    static uint16_t ink[2][4]; static int inited = 0;
    if (!inited){
        ink[0][0] = cr_rgb(0x28,0xE4,0x28); ink[0][1] = cr_rgb(0xE8,0xE0,0x28); ink[0][2] = cr_rgb(0x28,0xE0,0xE0); ink[0][3] = cr_rgb(0xDC,0xF0,0xDC);
        ink[1][0] = cr_rgb(0x28,0xE4,0x28); ink[1][1] = cr_rgb(0xE8,0x38,0x28); ink[1][2] = cr_rgb(0x40,0x54,0xF0); ink[1][3] = cr_rgb(0xC8,0x44,0xE8);
        inited = 1;
    }
    const uint16_t *pal = ink[model == M3];
    uint16_t *o = vbuf;
    for (int y = 0; y < H; y++){
        const uint8_t *s = ram + 0xC000 + y * 64;
        for (int i = 0; i < 48; i++){
            int b = s[i]; uint16_t col = pal[b >> 6];
            for (int bit = 1; bit < 0x40; bit <<= 1) *o++ = (b & bit) ? col : 0;
        }
    }
}
static const uint16_t *pmd_video(void){ return vbuf; }
// beeper: bit0 hradluje 1 kHz, bit1 4 kHz (bit 2 = primy vystup, trvale = DC -> ignorovan jako v JS)
static void pmd_audio(short *out, int n){
    static uint32_t ph1, ph4;
    const uint32_t st1 = (uint32_t)(((uint64_t)1000 << 32) / SND_RATE), st4 = (uint32_t)(((uint64_t)4000 << 32) / SND_RATE);
    int e = 0, bits = snd_nev ? -1 : snd_bits;
    static int last_bits;
    if (bits < 0) bits = last_bits;
    for (int i = 0; i < n; i++){
        long t = (long)i * FRAME_CYCLES / n;
        while (e < snd_nev && snd_ev_t[e] <= t) bits = snd_ev_b[e++];
        int v = 0;
        if (bits & 1) v += (ph1 < 0x80000000u) ? 3900 : -3900;
        if (bits & 2) v += (ph4 < 0x80000000u) ? 3900 : -3900;
        ph1 += st1; ph4 += st4;
        out[i] = v;
    }
    last_bits = snd_bits;
}

// ---------------- klavesnice ----------------
// kod: linka | maska << 4 ; 0x1000 = SHIFT, 0x2000 = STOP
#define K(l, m) ((l) | ((m) << 4))
enum { CK = 1, CN = 2, CT = 4, CM = 8, CL = 16 };
static const CrKey KEYS[] = {
    {0,0,1,"K0",K(0,CK)},{0,1,1,"K1",K(1,CK)},{0,2,1,"K2",K(2,CK)},{0,3,1,"K3",K(3,CK)},{0,4,1,"K4",K(4,CK)},
    {0,5,1,"K5",K(5,CK)},{0,6,1,"K6",K(6,CK)},{0,7,1,"K7",K(7,CK)},{0,8,1,"K8",K(8,CK)},{0,9,1,"K9",K(9,CK)},
    {0,10,1,"10",K(10,CK)},{0,11,1,"11",K(11,CK)},{0,12,1,"WK",K(12,CK)},{0,13,1,"CD",K(13,CK)},{0,14,1,"RC",K(14,CK)},
    {1,0,1,"1",K(0,CN)},{1,1,1,"2",K(1,CN)},{1,2,1,"3",K(2,CN)},{1,3,1,"4",K(3,CN)},{1,4,1,"5",K(4,CN)},
    {1,5,1,"6",K(5,CN)},{1,6,1,"7",K(6,CN)},{1,7,1,"8",K(7,CN)},{1,8,1,"9",K(8,CN)},{1,9,1,"0",K(9,CN)},
    {1,10,1,"_",K(10,CN)},{1,11,1,"}",K(11,CN)},{1,12,1,"IN",K(12,CN)},{1,13,1,"DL",K(13,CN)},{1,14,1,"CL",K(14,CN)},
    {2,0,1,"Q",K(0,CT)},{2,1,1,"W",K(1,CT)},{2,2,1,"E",K(2,CT)},{2,3,1,"R",K(3,CT)},{2,4,1,"T",K(4,CT)},
    {2,5,1,"Z",K(5,CT)},{2,6,1,"U",K(6,CT)},{2,7,1,"I",K(7,CT)},{2,8,1,"O",K(8,CT)},{2,9,1,"P",K(9,CT)},
    {2,10,1,"@",K(10,CT)},{2,11,1,"\\",K(11,CT)},{2,12,1,"<",K(12,CT)},{2,13,1,"HM",K(13,CT)},{2,14,1,">",K(14,CT)},
    {3,0,1,"A",K(0,CM)},{3,1,1,"S",K(1,CM)},{3,2,1,"D",K(2,CM)},{3,3,1,"F",K(3,CM)},{3,4,1,"G",K(4,CM)},
    {3,5,1,"H",K(5,CM)},{3,6,1,"J",K(6,CM)},{3,7,1,"K",K(7,CM)},{3,8,1,"L",K(8,CM)},{3,9,1,";",K(9,CM)},
    {3,10,1,":",K(10,CM)},{3,11,1,"]",K(11,CM)},{3,12,1,"^",K(12,CM)},{3,13,1,"EN",K(13,CM)},{3,14,1,"v",K(14,CM)},
    {4,0,1,"Y",K(1,CL)},{4,1,1,"X",K(2,CL)},{4,2,1,"C",K(3,CL)},{4,3,1,"V",K(4,CL)},{4,4,1,"B",K(5,CL)},
    {4,5,1,"N",K(6,CL)},{4,6,1,"M",K(7,CL)},{4,7,1,",",K(8,CL)},{4,8,1,".",K(9,CL)},{4,9,1,"/",K(10,CL)},
    {4,10,3,"EOL",K(14,CL)},{4,13,2,"ST",0x2000},
    {5,0,3,"SHF",0x1000,1},{5,3,9,"SPACE",K(0,CL)},{5,12,3,"SHF",0x1000,1},
};
#define NK ((int)(sizeof(KEYS) / sizeof(KEYS[0])))
static int find_code(int code){ for (int i = 0; i < NK; i++) if (KEYS[i].code == code) return i; return -1; }
static void pmd_keys(const uint8_t *down, int joy){
    memset(kcol, 0, sizeof(kcol)); kshst = 0;
    for (int i = 0; i < NK; i++) if (down[i]){
        int c = KEYS[i].code;
        if (c == 0x1000) kshst |= 0x20;
        else if (c == 0x2000) kshst |= 0x40;
        else kcol[c & 15] |= c >> 4;
    }
    // PIN pad: smery = kurzorove klavesy, fire = mezera
    if (joy & 1) kcol[14] |= CT;      // ->
    if (joy & 2) kcol[12] |= CT;      // <-
    if (joy & 4) kcol[14] |= CM;      // dolu
    if (joy & 8) kcol[12] |= CM;      // nahoru
    if (joy & 16) kcol[0] |= CL;      // mezera
}
static int pmd_otg(int code){
    static const int NUMS[12] = { KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9,KEY_0,KEY_MINUS,KEY_EQUAL };
    static const int TOPS[12] = { KEY_Q,KEY_W,KEY_E,KEY_R,KEY_T,KEY_Y,KEY_U,KEY_I,KEY_O,KEY_P,KEY_LEFTBRACE,KEY_RIGHTBRACE };
    static const int MIDS[12] = { KEY_A,KEY_S,KEY_D,KEY_F,KEY_G,KEY_H,KEY_J,KEY_K,KEY_L,KEY_SEMICOLON,KEY_APOSTROPHE,KEY_BACKSLASH };
    static const int LOWS[12] = { KEY_SPACE,KEY_Z,KEY_X,KEY_C,KEY_V,KEY_B,KEY_N,KEY_M,KEY_COMMA,KEY_DOT,KEY_SLASH,KEY_102ND };
    static const int FS[12] = { KEY_F1,KEY_F2,KEY_F3,KEY_F4,KEY_F5,KEY_F6,KEY_F7,KEY_F8,KEY_F9,KEY_F10,KEY_F11,KEY_F12 };
    for (int l = 0; l < 12; l++){
        if (code == NUMS[l]) return find_code(K(l, CN));
        if (code == TOPS[l]) return find_code(K(l, CT));
        if (code == MIDS[l]) return find_code(K(l, CM));
        if (code == LOWS[l]) return find_code(K(l, CL));
        if (code == FS[l]) return find_code(K(l, CK));
    }
    switch (code){
        case KEY_GRAVE: return find_code(K(12, CK));
        case KEY_TAB: return find_code(K(13, CK));
        case KEY_PAGEUP: return find_code(K(14, CK));
        case KEY_INSERT: return find_code(K(12, CN));
        case KEY_DELETE: return find_code(K(13, CN));
        case KEY_PAGEDOWN: return find_code(K(14, CN));
        case KEY_LEFT: case KEY_BACKSPACE: return find_code(K(12, CT));
        case KEY_HOME: return find_code(K(13, CT));
        case KEY_RIGHT: return find_code(K(14, CT));
        case KEY_UP: return find_code(K(12, CM));
        case KEY_END: return find_code(K(13, CM));
        case KEY_DOWN: return find_code(K(14, CM));
        case KEY_ENTER: case KEY_KPENTER: return find_code(K(14, CL));
        case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return find_code(0x1000);
        case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return find_code(0x2000);
    }
    return -1;
}
static const char *pmd_opt_name(int i){
    static const char *N[4] = { "PMD 85-1", "PMD 85-2", "PMD 85-2A", "PMD 85-3" };
    return N[i & 3];
}

// ---------------- stav ----------------
struct pmd_state { char magic[8]; int model; I8080 cpu; int reset_shadow, pc4, pc5, pio_a, pio_b, pio_c, pio_cwr, mod_b, mod_c, mod_cwr, mod_page; };
static int pmd_save(const char *path){
    FILE *f = fopen(path, "wb"); if (!f) return 0;
    struct pmd_state s; memset(&s, 0, sizeof(s)); memcpy(s.magic, "PMD85ST1", 8);
    s.model = model; s.cpu = cpu; s.reset_shadow = reset_shadow; s.pc4 = pc4; s.pc5 = pc5;
    s.pio_a = pio_a; s.pio_b = pio_b; s.pio_c = pio_c; s.pio_cwr = pio_cwr;
    s.mod_b = mod_b; s.mod_c = mod_c; s.mod_cwr = mod_cwr; s.mod_page = mod_page;
    int ok = fwrite(&s, sizeof(s), 1, f) == 1 && fwrite(ram, sizeof(ram), 1, f) == 1;
    fclose(f); return ok;
}
static int pmd_load(const char *path){
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    struct pmd_state s; static uint8_t r[0x10000];
    int ok = fread(&s, sizeof(s), 1, f) == 1 && !memcmp(s.magic, "PMD85ST1", 8) && fread(r, sizeof(r), 1, f) == 1;
    fclose(f);
    if (!ok) return 0;
    if (s.model != model) pmd_start(s.model, NULL);
    memcpy(ram, r, sizeof(ram)); { const I80Bus *b = cpu.bus; cpu = s.cpu; cpu.bus = b; } reset_shadow = s.reset_shadow; pc4 = s.pc4; pc5 = s.pc5;
    pio_a = s.pio_a; pio_b = s.pio_b; pio_c = s.pio_c; pio_cwr = s.pio_cwr;
    mod_b = s.mod_b; mod_c = s.mod_c; mod_cwr = s.mod_cwr; mod_page = s.mod_page;
    return 1;
}
static const char *pmd_status(void){
    if (tdata && tplaying){
        static char s[48]; snprintf(s, sizeof(s), "Kazeta %d/%d B", tpos, tlen); return s;
    }
    return g_status[0] ? g_status : NULL;
}

const Machine m_pmd85 = {
    .name = "PMD 85", .id = "pmd85", .exts = ".pmd.ptp.rmm.mrm",
    .w = W, .h = H,
    .keys = KEYS, .nkeys = NK, .kb_rows = 6, .kb_cols = 15,
    .key_enter = 70, .key_space = 73,
    .otg_key = pmd_otg,
    .opt_title = "Model", .opt_count = 4, .opt_name = pmd_opt_name,
    .start = pmd_start, .reset = pmd_reset, .frame = pmd_frame, .keys_apply = pmd_keys,
    .video = pmd_video, .audio = pmd_audio, .save_state = pmd_save, .load_state = pmd_load,
    .media_insert = pmd_media, .status = pmd_status,
    .help1 = "85-1: BASIC G + EOL spusti BASIC", .help2 = "Kazeta: MGLD 00, pak JUMP adresa",
    .demo = "demo paska (MGLD 00)",
};
