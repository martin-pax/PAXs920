// m_iq151.c — ZPA IQ 151 pro CS retro 8bit.
// Prevod webulatoru iq151 (src/iq151.js a spol., MIT, viz licence/): RAM 32K, monitor 4K (F000-FFFF,
// po resetu zrcadlo horni 2K od 0000 do OUT 80h bit0), VIDEO32 (1K EC00-EFFF, 32x32 znaku) / VIDEO64
// (2K E800-EFFF), GRAFIK (16K bitmapa 512x256, porty D0-D4), moduly BASIC 6 (C800-E7FF) a BASIC G
// (+ grafika B000-BFFF), 8255 (84-87) klavesnice 8x8 + SHIFT/CTRL/FA/FB na PC4-7 + reproduktor PC3,
// 8259 (88/89) s IRQ6 kazdych 20 ms, klavesa BR = IR5. CPU = i8080.c (bez zpomaleni videem).
// Programy: Intel HEX (i vicestupnovy - zavadec se prehraje na emulovanem CPU), blokovy BIN, HEXBIN.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <linux/input.h>
#include "machine.h"
#include "i8080.h"

#define CLOCK_HZ 2048000
#define FRAME_CYCLES (CLOCK_HZ / 50)       // = perioda IRQ6 (20 ms)
#ifdef CR_PC
#define W 512                                   // PC build: native 512 dots per line (no reduction to 320)
#else
#define W 320
#endif
#define H 256

extern const unsigned char iq_monitor[], iq_chars[], iq_basic6[], iq_basicg[], iq_basicg2[];
extern const unsigned char iq_demo[]; extern const unsigned iq_demo_len;

enum { O_B6, O_BG, O_MON, O_B6V64 };
static int opt;
static I8080 cpu;
static uint8_t ram[0x8000], vram[2048], gram[16384];
static int video64, module;                  // module: 0 nic, 1 BASIC 6, 2 BASIC G
static int reset_overlay;
static int ppi[4];
static uint8_t krows[8]; static int k_shift, k_ctrl, k_fa, k_fb;
static int g_pa, g_pb, g_pc, g_init;           // GRAFIK 8255
static uint16_t vbuf[W * H];
static char g_status[48];
// 8259
static int pic_icw1, pic_icw2, pic_icw4, pic_imr, pic_irr, pic_isr, pic_phase, pic_read_isr, pic_poll, pic_init;
// zvuk
#define NEV 8192
static int ev_t[NEV], ev_v[NEV], nev, spk_level;
static uint32_t frame_start;
// program k zavedeni
static uint8_t *prog; static int prog_len, prog_wait;

// ---------------- 8259 ----------------
static int highest(int bits){ for (int n = 0; n < 8; n++) if (bits & (1 << n)) return n; return -1; }
static void pic_reset(void){ pic_icw1 = pic_icw2 = pic_icw4 = pic_imr = pic_irr = pic_isr = pic_phase = 0; pic_read_isr = pic_poll = pic_init = 0; }
static int pic_pending(void){
    if (!pic_init) return -1;
    int n = highest(pic_irr & ~pic_imr), act = highest(pic_isr);
    return n >= 0 && (act < 0 || n < act) ? n : -1;
}
static void pic_ack(int n){ pic_irr &= ~(1 << n); if (!(pic_icw4 & 2)) pic_isr |= 1 << n; }
static int pic_vector(int n){
    int low = (pic_icw1 & 4) ? ((pic_icw1 & 0xE0) | (n << 2)) : ((pic_icw1 & 0xC0) | (n << 3));
    return ((pic_icw2 << 8) | low) & 0xFFFF;
}
static void pic_write(int port, int v){
    if (!(port & 1)){
        if (v & 0x10){ pic_icw1 = v; pic_phase = 2; pic_imr = pic_irr = pic_isr = 0; pic_init = 0; return; }
        if (v & 0x08){ if (v & 2) pic_read_isr = v & 1; pic_poll = (v & 4) != 0; return; }
        if ((v & 0xE0) == 0x20){ int n = highest(pic_isr); if (n >= 0) pic_isr &= ~(1 << n); }
        else if ((v & 0xE0) == 0x60) pic_isr &= ~(1 << (v & 7));
    } else if (pic_phase){
        if (pic_phase == 2){ pic_icw2 = v; pic_phase = (pic_icw1 & 2) ? ((pic_icw1 & 1) ? 4 : 0) : 3; }
        else if (pic_phase == 3) pic_phase = (pic_icw1 & 1) ? 4 : 0;
        else { pic_icw4 = v; pic_phase = 0; }
        if (!pic_phase) pic_init = 1;
    } else pic_imr = v;
}
static int pic_read(int port){
    if (port & 1) return pic_imr;
    if (pic_poll){ pic_poll = 0; int n = pic_pending(); if (n < 0) return 0; pic_ack(n); return 0x80 | n; }
    return pic_read_isr ? pic_isr : pic_irr;
}
static int iq_intack(void){ int n = pic_pending(); if (n < 0) return -1; pic_ack(n); return pic_vector(n); }

// ---------------- pamet ----------------
static int vstart(void){ return video64 ? 0xE800 : 0xEC00; }
static int in_module(int a){
    if (module && a >= 0xC800 && a < 0xE800) return 1;
    if (module == 2 && a >= 0xB000 && a < 0xC000) return 1;
    return 0;
}
static int iq_rd(int a){
    if (reset_overlay && a < 0x800) return iq_monitor[0x800 + a];
    if (a >= 0xF000) return iq_monitor[a - 0xF000];
    if (a >= vstart() && a < 0xF000) return vram[a - vstart()];
    if (in_module(a)){
        if (module == 2 && a < 0xC000) return iq_basicg2[a - 0xB000];
        return module == 2 ? iq_basicg[a - 0xC800] : iq_basic6[a - 0xC800];
    }
    if (a < 0x8000) return ram[a];
    return (a == 0xC800 && !module) ? 0xFF : 0xFF;
}
static void iq_wr(int a, int v){
    if (a >= vstart() && a < 0xF000) vram[a - vstart()] = v;
    else if (a < 0x8000 && !in_module(a)) ram[a] = v;
}

// ---------------- 8255 + klavesnice ----------------
static int readA(int b){ int x = 0xFF; for (int r = 0; r < 8; r++) if (!(b & (1 << r))) x &= krows[r]; return x; }
static int readB(int a){ int x = 0xFF; for (int r = 0; r < 8; r++) if ((krows[r] | a) != 0xFF) x &= ~(1 << r); return x; }
static int ppi_read(int reg){
    int ctl = ppi[3];
    if (reg == 0) return (ctl & 0x10) ? readA(ppi[1]) : ppi[0];
    if (reg == 1) return (ctl & 0x02) ? readB(ppi[0]) : ppi[1];
    if (reg == 2){
        int v = ppi[2];
        if (ctl & 0x08){
            int hi = 0xF0;
            if (k_shift) hi &= ~0x10;
            if (k_ctrl) hi &= ~0x20;
            if (k_fa) hi &= ~0x40;
            if (k_fb) hi &= ~0x80;
            v = (v & 0x0F) | hi;
        }
        if (ctl & 0x01) v = (v & 0xF0) | 0x0F;
        return v;
    }
    return 0xFF;
}
static void ppi_write(int reg, int v){
    if (reg == 3){
        if (v & 0x80){ ppi[0] = ppi[1] = ppi[2] = 0; ppi[3] = v; }
        else { int bit = (v >> 1) & 7; ppi[2] = (ppi[2] & ~(1 << bit)) | ((v & 1) << bit); }
    } else ppi[reg] = v;
    int lv = (ppi[2] >> 3) & 1;
    if (lv != spk_level){ spk_level = lv; if (nev < NEV){ ev_t[nev] = cpu.cycles - frame_start; ev_v[nev] = lv; nev++; } }
}
// GRAFIK
static int g_off(void){ return (255 - g_pb) * 64 + (g_pa & 63); }
static void grafik_write(int port, int v){
    if (port == 0xD3){
        if (v & 0x80){ g_pa = g_pb = g_pc = 0; g_init = (v == 0x80); }
        else { int bit = (v >> 1) & 7; g_pc = (g_pc & ~(1 << bit)) | ((v & 1) << bit); }
        return;
    }
    if (port == 0xD0){ g_pa = v; return; }
    if (port == 0xD1){ g_pb = v; return; }
    if (port == 0xD2){ g_pc = v; return; }
    if (port != 0xD4 || !(g_init && (g_pc & 0x80))) return;
    int o = g_off();
    if (!(g_pc & 1)){
        int m = 1 << ((v >> 5) & 7);
        gram[o] = (g_pc & 2) ? (gram[o] & ~m) : (gram[o] | m);
    } else gram[o] = v;
}
static int iq_in(int p){
    if (p >= 0x84 && p <= 0x87) return ppi_read(p - 0x84);
    if (p == 0x88 || p == 0x89) return pic_read(p - 0x88);
    if (p == 0xD4) return (g_init && (g_pc & 0x80)) ? gram[g_off()] : 0xFF;
    if (p >= 0xFC) return video64 ? 0xFE : 0xFF;
    return 0xFF;
}
static void iq_out(int p, int v){
    if (p == 0x80){ if (v & 1) reset_overlay = 0; }
    else if (p >= 0x84 && p <= 0x87) ppi_write(p - 0x84, v);
    else if (p == 0x88 || p == 0x89) pic_write(p - 0x88, v);
    else if (p >= 0xD0 && p <= 0xD4) grafik_write(p, v);
}

// ---------------- programy (HEX / BIN / HEXBIN) ----------------
static int hexv(int c){ return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
// spusti podprogram (CALL addr) s bezicim casem a IRQ6, dokud se nevrati
static int call_sub(int addr){
    int sentinel = cpu.pc, sp = cpu.sp;
    cpu.sp = (cpu.sp - 2) & 0xFFFF; iq_wr(cpu.sp, sentinel & 255); iq_wr((cpu.sp + 1) & 0xFFFF, sentinel >> 8);
    cpu.pc = addr & 0xFFFF; cpu.halted = 0;
    int irq = 0;
    for (long t = 0; t < 30L * CLOCK_HZ;){
        if (cpu.pc == sentinel && cpu.sp == sp) return 1;
        int c = i80_step(&cpu); t += c; irq += c;
        if (irq >= FRAME_CYCLES){ irq -= FRAME_CYCLES; pic_irr |= 1 << 6; }
    }
    return 0;
}
// Intel HEX: zapisy a volani v poradi souboru (vicestupnovy zavadec); vrati start nebo -1
static int run_hex(const uint8_t *d, int n, int exec){
    int stages = 1, eof = 0, start = -1, eof_addr = 0, last_eof = 0, base = 0;
    int last_data_pos = -1, last_call_pos = -1, last_call = -1, pos_idx = 0;
    // 1. pruchod: najit, ktera volani jsou start (za poslednimi daty)
    for (int pass = 0; pass < 2; pass++){
        stages = 1; eof = 0; base = 0; pos_idx = 0;
        int i = 0;
        while (i < n){
            int j = i; while (j < n && d[j] != 10 && d[j] != 13) j++;
            int a = i; while (a < j && d[a] != ':') { if (d[a] != ' ' && d[a] != 0x1A && d[a] != 0 && d[a] != '\t') break; a++; }
            if (a < j && d[a] == ':' && j - a >= 11){
                if (eof){ eof = 0; stages++; }
                uint8_t rec[300]; int rl = 0, bad = 0;
                for (int k = a + 1; k + 1 < j && rl < 300; k += 2){ int h = hexv(d[k]), l = hexv(d[k + 1]); if (h < 0 || l < 0){ bad = 1; break; } rec[rl++] = h * 16 + l; }
                if (!bad && rl >= 5 && rl == rec[0] + 5){
                    int size = rec[0], off = (rec[1] << 8) | rec[2], kind = rec[3];
                    if (kind == 0){
                        if (size == 0){
                            if (stages > 1 && off != 0xFFFF){
                                if (pass == 0){ last_call_pos = pos_idx; last_call = off; }
                                else if (exec && !(pos_idx == last_call_pos && last_call_pos > last_data_pos)) call_sub(off);
                            }
                        } else {
                            if (pass == 0) last_data_pos = pos_idx;
                            else if (exec) for (int k = 0; k < size; k++) iq_wr((base + off + k) & 0xFFFF, rec[4 + k]);
                        }
                        pos_idx++;
                    } else if (kind == 1){ if (stages == 1) eof_addr = off; last_eof = off; eof = 1; }
                    else if (kind == 2 && size == 2) base = ((rec[4] << 8) | rec[5]) << 4;
                    else if (kind == 4 && size == 2) base = 0;
                    else if ((kind == 3 || kind == 5) && size == 4) start = ((rec[6] << 8) | rec[7]) & 0xFFFF;
                }
            }
            i = j; while (i < n && (d[i] == 10 || d[i] == 13)) i++;
        }
    }
    if (start >= 0) return start;
    if (stages > 1){
        if (last_eof) return last_eof;
        if (last_call >= 0 && last_call_pos > last_data_pos) return last_call;
    }
    return eof_addr ? eof_addr : -1;
}
static int run_block_bin(const uint8_t *d, int n){
    int pos = 0, start = -1;
    while (pos < n){
        int typ = d[pos++];
        if (typ == 1 && pos + 4 <= n){
            int a = d[pos] | (d[pos + 1] << 8), l = d[pos + 2] | (d[pos + 3] << 8); pos += 4;
            if (pos + l > n) break;
            for (int k = 0; k < l; k++) iq_wr((a + k) & 0xFFFF, d[pos + k]);
            pos += l;
        } else if (typ == 2 && pos + 2 <= n){ start = d[pos] | (d[pos + 1] << 8); break; }
        else break;
    }
    return start;
}
static void apply_program(void){
    int start = -1;
    const uint8_t *d = prog; int n = prog_len;
    if (n > 0 && d[0] == 0x01) start = run_block_bin(d, n);
    else {
        // HEXBIN: za EOF zaznamem HEX nasleduje blokovy BIN
        int cut = n;
        for (int i = 0; i + 11 <= n; i++)
            if (d[i] == ':' && !memcmp(d + i, ":00", 3) && d[i + 7] == '0' && d[i + 8] == '1'){
                int j = i + 11; while (j < n && (d[j] == 10 || d[j] == 13)) j++;
                if (j < n && d[j] == 0x01){ cut = j; break; }
            }
        start = run_hex(d, cut, 1);
        if (cut < n){ int s2 = run_block_bin(d + cut, n - cut); if (s2 >= 0) start = s2; }
    }
    if (start >= 0){ cpu.pc = start; cpu.halted = 0; }
    snprintf(g_status, sizeof(g_status), start >= 0 ? "Program spusten od %04X" : "Program nahran (bez startu)", start & 0xFFFF);
}
static int iq_media(const char *path){
    static uint8_t buf[1 << 18];
    const uint8_t *src; int n;
    if (!strcmp(path, ":demo")){ src = iq_demo; n = iq_demo_len; if (!n){ snprintf(g_status, sizeof(g_status), "Ukazka neni v teto verzi"); return 0; } }
    else { n = cr_load_file(path, buf, sizeof(buf)); if (n <= 0) return 0; src = buf; }
    free(prog); prog = malloc(n); if (!prog) return 0;
    memcpy(prog, src, n); prog_len = n; prog_wait = 100;     // az monitor nabehne (2 s)
    snprintf(g_status, sizeof(g_status), "Program se zavede za 2 s");
    return 1;
}

// ---------------- stroj ----------------
static void iq_reset(void){
    memset(ram, 0, sizeof(ram)); memset(vram, 0, sizeof(vram)); memset(gram, 0, sizeof(gram));
    static const I80Bus bus = { iq_rd, iq_wr, iq_in, iq_out };
    cpu.bus = &bus; cpu.intack = iq_intack; cpu.video_wait = 0; i80_reset(&cpu);
    reset_overlay = 1; ppi[0] = ppi[1] = ppi[2] = 0xFF; ppi[3] = 0x9B;
    pic_reset(); g_pa = g_pb = g_pc = g_init = 0;
    memset(krows, 0xFF, sizeof(krows)); k_shift = k_ctrl = k_fa = k_fb = 0;
    spk_level = 0; nev = 0;
}
static void iq_start(int o, const char *media){
    opt = o & 3;
    video64 = opt == O_B6V64;
    module = opt == O_BG ? 2 : opt == O_MON ? 0 : 1;
    free(prog); prog = NULL; prog_wait = 0; g_status[0] = 0;
    iq_reset();
    if (media) iq_media(media);
}
static void iq_frame(void){
    frame_start = cpu.cycles; nev = 0;
    if (prog_wait && --prog_wait == 0){ apply_program(); free(prog); prog = NULL; frame_start = cpu.cycles; nev = 0; }
    int done = 0;
    while (done < FRAME_CYCLES) done += i80_step(&cpu);
    pic_irr |= 1 << 6;                                   // IRQ6 kazdych 20 ms
    // obraz: text (VIDEO32 roztazeny na 512 / VIDEO64) OR GRAFIK 512x256, pak 512 -> 320 (OR sousednich bodu)
    int cols = video64 ? 64 : 32, gvis = g_init && (g_pc & 0x08);
    static uint8_t line[512];
    for (int y = 0; y < 256; y++){
        const uint8_t *trow = vram + (y >> 3) * cols; int gr = y & 7;
        for (int x = 0; x < 512; x++){
            int tc = video64 ? x >> 3 : x >> 4, gb = video64 ? x & 7 : (x >> 1) & 7;
            int code = trow[tc];
            int on = ((iq_chars[(code & 127) * 8 + gr] & (0x80 >> gb)) != 0) != ((code & 0x80) != 0);
            if (gvis && (gram[y * 64 + (x >> 3)] & (1 << (x & 7)))) on = 1;
            line[x] = on;
        }
        uint16_t *o = vbuf + y * W;
        for (int x = 0; x < W; x++){
            int a = x * 512 / W, b = (x + 1) * 512 / W, on = 0;
            for (int k = a; k < b; k++) on |= line[k];
            o[x] = on ? cr_rgb(191, 233, 171) : cr_rgb(6, 17, 10);
        }
    }
}
static const uint16_t *iq_video(void){ return vbuf; }
// reproduktor: podil casu v 1 behem vzorku, horni propust
static void iq_audio(short *out, int n){
    static int level, hp_x, hp_y;
    int e = 0;
    for (int i = 0; i < n; i++){
        long t0 = (long)i * FRAME_CYCLES / n, t1 = (long)(i + 1) * FRAME_CYCLES / n, hi = 0, t = t0;
        while (e < nev && ev_t[e] < t1){ int te = ev_t[e] < t0 ? t0 : ev_t[e]; if (level) hi += te - t; t = te; level = ev_v[e++]; }
        if (level) hi += t1 - t;
        int x = (int)(hi * 13000 / (t1 - t0 ? t1 - t0 : 1));
        hp_y = x - hp_x + hp_y * 254 / 256; hp_x = x;
        out[i] = hp_y;
    }
}

// ---------------- klavesnice ----------------
// kod: index v matici (radek*8+sloupec) ; 0x100 SHIFT, 0x200 CTRL, 0x400 FA, 0x800 FB, 0x1000 BR
static const uint8_t KEY_CODES[64] = {
    0x31,0x32,0x33,0x34,0x35,0x36,0x37,0x38, 0x51,0x57,0x45,0x52,0x54,0x59,0x55,0x49,
    0x41,0x53,0x44,0x46,0x47,0x48,0x4a,0x4b, 0x5a,0x58,0x43,0x56,0x42,0x4e,0x4d,0x2c,
    0x39,0x4f,0x4c,0x2e,0x0d,0x1d,0x1c,0x01, 0x30,0x50,0x3b,0x2f,0x5c,0x1e,0x08,0x02,
    0x5e,0x5b,0x5d,0x1a,0x05,0x0b,0x0c,0x04, 0x2d,0x40,0x3a,0x20,0x5f,0x19,0x18,0x03,
};
static int mpos(int code){ for (int i = 0; i < 64; i++) if (KEY_CODES[i] == code) return i; return 0; }
#define KP(ch) mpos(ch)
static CrKey KEYS[] = {
    {0,0,1,"1",0x31},{0,1,1,"2",0x32},{0,2,1,"3",0x33},{0,3,1,"4",0x34},{0,4,1,"5",0x35},{0,5,1,"6",0x36},
    {0,6,1,"7",0x37},{0,7,1,"8",0x38},{0,8,1,"9",0x39},{0,9,1,"0",0x30},{0,10,1,"-",0x2d},{0,11,1,"^",0x5e},
    {1,0,1,"Q",0x51},{1,1,1,"W",0x57},{1,2,1,"E",0x45},{1,3,1,"R",0x52},{1,4,1,"T",0x54},{1,5,1,"Y",0x59},
    {1,6,1,"U",0x55},{1,7,1,"I",0x49},{1,8,1,"O",0x4f},{1,9,1,"P",0x50},{1,10,1,"@",0x40},{1,11,1,"[",0x5b},
    {2,0,1,"A",0x41},{2,1,1,"S",0x53},{2,2,1,"D",0x44},{2,3,1,"F",0x46},{2,4,1,"G",0x47},{2,5,1,"H",0x48},
    {2,6,1,"J",0x4a},{2,7,1,"K",0x4b},{2,8,1,"L",0x4c},{2,9,1,";",0x3b},{2,10,1,":",0x3a},{2,11,1,"]",0x5d},
    {3,0,1,"Z",0x5a},{3,1,1,"X",0x58},{3,2,1,"C",0x43},{3,3,1,"V",0x56},{3,4,1,"B",0x42},{3,5,1,"N",0x4e},
    {3,6,1,"M",0x4d},{3,7,1,",",0x2c},{3,8,1,".",0x2e},{3,9,1,"/",0x2f},{3,10,1,"\\",0x5c},{3,11,1,"_",0x5f},
    {4,0,2,"SHF",0x100,1},{4,2,2,"CTL",0x200,1},{4,4,4,"SPACE",0x20},{4,8,2,"CR",0x0d},{4,10,1,"DL",0x1d},{4,11,1,"IN",0x1c},
    {5,0,1,"<",0x08},{5,1,1,">",0x18},{5,2,1,"^",0x19},{5,3,1,"v",0x1a},{5,4,1,"HM",0x0c},{5,5,1,"BR",0x1000},
    {5,6,1,"FA",0x400,1},{5,7,1,"FB",0x800,1},{5,8,1,"0B",0x0b},{5,9,1,"1E",0x1e},{5,10,1,"01",0x01},{5,11,1,"05",0x05},
};
#define NK ((int)(sizeof(KEYS) / sizeof(KEYS[0])))
static int find_code(int c){ for (int i = 0; i < NK; i++) if (KEYS[i].code == c) return i; return -1; }
static int br_prev;
static void iq_keys(const uint8_t *down, int joy){
    memset(krows, 0xFF, sizeof(krows)); k_shift = k_ctrl = k_fa = k_fb = 0;
    int br = 0;
#define PRESS(code) do { int i_ = mpos(code); krows[i_ >> 3] &= ~(1 << (i_ & 7)); } while (0)
    for (int i = 0; i < NK; i++) if (down[i]){
        int c = KEYS[i].code;
        if (c == 0x100) k_shift = 1; else if (c == 0x200) k_ctrl = 1;
        else if (c == 0x400) k_fa = 1; else if (c == 0x800) k_fb = 1;
        else if (c == 0x1000) br = 1;
        else PRESS(c);
    }
    // PIN pad: smery = kurzorove klavesy, fire = mezera
    if (joy & 1) PRESS(0x18);
    if (joy & 2) PRESS(0x08);
    if (joy & 4) PRESS(0x1a);
    if (joy & 8) PRESS(0x19);
    if (joy & 16) PRESS(0x20);
#undef PRESS
    if (br && !br_prev) pic_irr |= 1 << 5;                // BR -> IR5 (hrana)
    br_prev = br;
}
static int iq_otg(int code){
    switch (code){
        case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return find_code(0x100);
        case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return find_code(0x200);
        case KEY_LEFTALT: return find_code(0x400);
        case KEY_RIGHTALT: return find_code(0x800);
        case KEY_SPACE: return find_code(0x20);
        case KEY_ENTER: case KEY_KPENTER: return find_code(0x0d);
        case KEY_BACKSPACE: case KEY_DELETE: return find_code(0x1d);
        case KEY_INSERT: return find_code(0x1c);
        case KEY_LEFT: return find_code(0x08);
        case KEY_RIGHT: return find_code(0x18);
        case KEY_UP: return find_code(0x19);
        case KEY_DOWN: return find_code(0x1a);
        case KEY_HOME: return find_code(0x0c);
        case KEY_PAGEUP: return find_code(0x0b);
        case KEY_PAGEDOWN: return find_code(0x1e);
        case KEY_F5: return find_code(0x05);
        case KEY_END: case KEY_PAUSE: return find_code(0x1000);
        case KEY_MINUS: return find_code(0x2d);
        case KEY_EQUAL: return find_code(0x5e);
        case KEY_LEFTBRACE: return find_code(0x5b);
        case KEY_RIGHTBRACE: return find_code(0x5d);
        case KEY_SEMICOLON: return find_code(0x3b);
        case KEY_APOSTROPHE: return find_code(0x3a);
        case KEY_BACKSLASH: return find_code(0x5c);
        case KEY_COMMA: return find_code(0x2c);
        case KEY_DOT: return find_code(0x2e);
        case KEY_SLASH: return find_code(0x2f);
        case KEY_GRAVE: return find_code(0x40);
    }
    static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
    int ch = 0;
    if (code >= KEY_1 && code <= KEY_9) ch = '1' + code - KEY_1;
    else if (code == KEY_0) ch = '0';
    else if (code >= KEY_Q && code <= KEY_P) ch = row1[code - KEY_Q];
    else if (code >= KEY_A && code <= KEY_L) ch = row2[code - KEY_A];
    else if (code >= KEY_Z && code <= KEY_M) ch = row3[code - KEY_Z];
    return ch ? find_code(ch) : -1;
}
static const char *iq_opt_name(int i){
    static const char *N[4] = { "BASIC 6", "BASIC G", "Monitor", "BASIC 6 + VIDEO 64" };
    return N[i & 3];
}

// ---------------- stav ----------------
struct iq_state {
    char magic[8]; int opt; I8080 cpu; int reset_overlay, ppi[4], g_pa, g_pb, g_pc, g_init;
    int pic[10];
};
static int iq_save(const char *path){
    FILE *f = fopen(path, "wb"); if (!f) return 0;
    struct iq_state s; memset(&s, 0, sizeof(s)); memcpy(s.magic, "IQ151ST1", 8);
    s.opt = opt; s.cpu = cpu; s.reset_overlay = reset_overlay; memcpy(s.ppi, ppi, sizeof(ppi));
    s.g_pa = g_pa; s.g_pb = g_pb; s.g_pc = g_pc; s.g_init = g_init;
    int P[10] = { pic_icw1, pic_icw2, pic_icw4, pic_imr, pic_irr, pic_isr, pic_phase, pic_read_isr, pic_poll, pic_init };
    memcpy(s.pic, P, sizeof(P));
    int ok = fwrite(&s, sizeof(s), 1, f) == 1 && fwrite(ram, sizeof(ram), 1, f) == 1 &&
             fwrite(vram, sizeof(vram), 1, f) == 1 && fwrite(gram, sizeof(gram), 1, f) == 1;
    fclose(f); return ok;
}
static int iq_load(const char *path){
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    struct iq_state s; static uint8_t r[0x8000], v[2048], g[16384];
    int ok = fread(&s, sizeof(s), 1, f) == 1 && !memcmp(s.magic, "IQ151ST1", 8) &&
             fread(r, sizeof(r), 1, f) == 1 && fread(v, sizeof(v), 1, f) == 1 && fread(g, sizeof(g), 1, f) == 1;
    fclose(f);
    if (!ok) return 0;
    if (s.opt != opt) iq_start(s.opt, NULL);
    memcpy(ram, r, sizeof(ram)); memcpy(vram, v, sizeof(vram)); memcpy(gram, g, sizeof(gram));
    { const I80Bus *b = cpu.bus; cpu = s.cpu; cpu.bus = b; cpu.intack = iq_intack; }
    reset_overlay = s.reset_overlay; memcpy(ppi, s.ppi, sizeof(ppi));
    g_pa = s.g_pa; g_pb = s.g_pb; g_pc = s.g_pc; g_init = s.g_init;
    pic_icw1 = s.pic[0]; pic_icw2 = s.pic[1]; pic_icw4 = s.pic[2]; pic_imr = s.pic[3]; pic_irr = s.pic[4];
    pic_isr = s.pic[5]; pic_phase = s.pic[6]; pic_read_isr = s.pic[7]; pic_poll = s.pic[8]; pic_init = s.pic[9];
    return 1;
}
static const char *iq_status(void){ return g_status[0] ? g_status : NULL; }

const Machine m_iq151 = {
    .name = "IQ 151", .id = "iq151", .exts = ".hex.ihx.bin.hexbin",
    .w = W, .h = H,
    .keys = KEYS, .nkeys = NK, .kb_rows = 6, .kb_cols = 12,
    .key_enter = 51, .key_space = 50,
    .otg_key = iq_otg,
    .opt_title = "Sestava", .opt_count = 4, .opt_name = iq_opt_name,
    .start = iq_start, .reset = iq_reset, .frame = iq_frame, .keys_apply = iq_keys,
    .video = iq_video, .audio = iq_audio, .save_state = iq_save, .load_state = iq_load,
    .media_insert = iq_media, .status = iq_status,
    .help1 = "Programy .hex: BASIC G sestava", .help2 = "BR = End  FA/FB = Alt",
    .demo = "Hlipa (hra)",
};
