// m_tns.c — TNS (Tesla Strasnice) GC pro CS retro 8bit.
// Prevod Java emulatoru TNS (src/machine/*.java, licence viz licence/): Z80, fyzicka pamet 1 MB po 8K strankach
// (RAM 256 KB + videoRAM 64 KB na E0000), boot ROM GC do prvniho OUT, mapovani MAP (port 5C/5E, zpozdeni
// 2 pristupy), kopirovani mezi strankami PFL (port 3A), retezec priorit preruseni (AP: kazde cteni operacniho
// kodu posune na dalsi lichy port, maska z OUT do licheho portu), radic disket WD (porty 60-6E, 8" SD 77x26x128),
// grafika GRAFIK (text 64x21 / 512x256 / 128x256, 16 barev GRBI, VSYNC preruseni) a klavesnice (kod znaku).
// CPU = z80emu (cteni M1 pres Z80_FETCH_OPCODE, 16bitove porty).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <linux/input.h>
#include "machine.h"
#include "z80emu.h"
#include "z80user.h"

#define T_FRAME 40000
#ifdef CR_PC
#define W 512                                   // PC build: native 512 dots per line (no reduction to 320)
#else
#define W 320
#endif
#define H 256
#define NPAGES 128
#define PAGE 8192

extern const unsigned char tns_boot_gc[], tns_boot_sc[], tns_chars[], tns_chars_itk[];
extern const unsigned char tns_disk_demo_z[], tns_disk_testy_z[];
extern const unsigned tns_disk_demo_z_len, tns_disk_testy_z_len;
int cr_inflate(const unsigned char *src, unsigned srclen, unsigned char *dst, unsigned dstlen);   // cr_zlib.c

static Z80_STATE cpu;
static int halted, opt_disk, sc;           // sc = 1: TNS SC (video ITK, boot SC)
static uint8_t *phys;                    // 1 MB
static int boot, fdcsync, runap, ap, pfr, pfw, mapp, mapa, pflp, int_line;
static int map[2][8];
static int mape[4], pfle[4];
static int mask[128];
static long long tick;
static uint16_t vbuf[W * H];
static char g_status[48];
// klavesnice
static int key_code, key_pressed;
// grafika
static int g_mode, g_ir, itk_ir;
static long long frame_t0;
static int autoboot;                     // automaticky napsat F0 na vyzvu boot ROM                    // tick na zacatku snimku (zatemneni = prvnich 1000 T)

// ---------------- disky (WD) ----------------
#define BPS 128
#define SECS 26
#define TRKS 77
#define DSIZE (BPS * SECS * TRKS)
typedef struct { uint8_t *img; char path[300]; int dirty; } Drive;
static Drive drv[4];
static int wd_open, wd_trk, wd_sec, wd_ctl, wd_res, wd_dat, wd_stat, wd_cnt, wd_tmo, wd_mode, wd_ir, wd_to;
static long wd_pos;
static uint8_t wd_bb[1024];
// buffer radice (RingBuffer.java): JEDEN kruhovy ukazatel pro zapis i cteni; nuluje ho zapis rezimu (bit0 = 0)
static uint8_t rb[1024]; static int rb_pos;
enum { W_IDLE, W_READ, W_WRITE, W_HEAD, W_SEEK };
static void rb_reset(void){ rb_pos = 0; }
static void rb_put(int v){ rb[rb_pos] = v; rb_pos = (rb_pos + 1) & 1023; }
static int rb_get(void){ int v = rb[rb_pos]; rb_pos = (rb_pos + 1) & 1023; return v; }

static void tick_add(int n){
    tick += n;
    if (wd_to > 0){
        wd_to -= n;
        if (wd_to < 1){
            wd_res = (wd_stat == W_SEEK && wd_trk == 0) ? 0x04 : 0;
            wd_ir = 1; wd_stat = W_IDLE;
        }
    }
}
static void wd_reset(void){ wd_trk = 0; wd_sec = 1; wd_ctl = 0; wd_res = 0x04; wd_dat = 0; wd_cnt = 0; wd_tmo = 0; wd_stat = W_IDLE; wd_ir = 0; }
static int wd_find(void){
    if (wd_sec < 1 || wd_sec > SECS || wd_trk < 0 || wd_trk > TRKS - 1) return 0;
    wd_pos = (long)wd_trk * SECS * BPS + (wd_sec - 1) * BPS;
    return 1;
}
static void wd_flush(int d){
    // zapis zpet do souboru (jen u disket nactenych ze souboru)
    if (drv[d].path[0] && drv[d].dirty){
        FILE *f = fopen(drv[d].path, "r+b");
        if (f){ fwrite(drv[d].img, 1, DSIZE, f); fclose(f); }
        drv[d].dirty = 0;
    }
}
static void wd_state(char t){
    if (wd_stat != W_IDLE){ if (++wd_tmo > 148){ wd_stat = W_IDLE; wd_res = 0; } }
    if (wd_stat == W_READ && t == 'R' && wd_cnt == BPS){
        wd_cnt = 0;
        if (wd_ctl & 0x10){
            wd_sec++;
            if (wd_find()){
                memcpy(wd_bb, drv[wd_open - 1].img + wd_pos, BPS);
                if (wd_mode & 0x08) for (int i = 0; i < BPS; i++) rb_put(wd_bb[i]);
                wd_tmo = 0;
            } else { wd_stat = W_IDLE; wd_res = 0; wd_ir = 1; }
        } else { wd_stat = W_IDLE; wd_res = 0; wd_ir = 1; }
    }
    if (wd_stat == W_HEAD && t == 'R' && wd_cnt == 6){ wd_stat = W_IDLE; wd_res = 0; wd_ir = 1; }
    if (wd_stat == W_SEEK && t == 'S'){
        if (++wd_cnt == 8){ wd_stat = W_IDLE; wd_res = wd_trk == 0 ? 0x04 : 0; wd_ir = 1; }
    }
    if (wd_stat == W_WRITE && t == 'W' && wd_cnt == BPS && !(wd_mode & 0x08)){
        // zapis po bajtech (bez bufferu): po celem sektoru zapsat
        memcpy(drv[wd_open - 1].img + wd_pos, wd_bb, BPS); drv[wd_open - 1].dirty = 1;
        wd_stat = W_IDLE; wd_res = 0; wd_ir = 1;
    }
}
static void wd_cmd(int v){
#ifdef TNS_DEBUG
    fprintf(stderr, "[WD] cmd %02X trk %d sec %d dat %d open %d mode %02X pc %04X\n", v, wd_trk, wd_sec, wd_dat, wd_open, wd_mode, cpu.pc);
#endif
    wd_ctl = v; wd_ir = 0;
    int c = v & 0xF0;
    if (c == 0x00 || c == 0x10){                         // RESTORE / SEEK
        int track = c ? wd_dat : 0;
        if (!wd_open){ wd_res = 0x80 | (wd_trk == 0 ? 0x04 : 0); }
        else { if (wd_mode & 0x08) wd_to = 50; wd_res = 0x01; wd_stat = W_SEEK; wd_cnt = 0; wd_trk = track; }
    } else if (c == 0x80 || c == 0x90){                  // READ
        if (!wd_open) wd_res = 0x80;
        else if (wd_find()){
            wd_res = 0x01;
            memcpy(wd_bb, drv[wd_open - 1].img + wd_pos, BPS); wd_cnt = 0;
            if (wd_mode & 0x08){ for (int i = 0; i < BPS; i++) rb_put(wd_bb[i]); wd_cnt = BPS; wd_to = 50; }
            wd_stat = W_READ; wd_res |= 0x02;
        } else { wd_res = 0x10; wd_ir = 1; }
    } else if (c == 0xA0 || c == 0xB0){                  // WRITE
        if (!wd_open) wd_res = 0x80;
        else if (wd_find()){
            wd_res = 0x01; wd_cnt = 0;
            if (wd_mode & 0x08){
                wd_cnt = BPS;
                for (int i = 0; i < BPS; i++) wd_bb[i] = rb_get();
                memcpy(drv[wd_open - 1].img + wd_pos, wd_bb, BPS); drv[wd_open - 1].dirty = 1;
                wd_to = 50;
            }
            wd_stat = W_WRITE; wd_res |= 0x02;
        } else { wd_res = 0x10; wd_ir = 1; }
    } else if (c == 0xC0){                               // READ ADDRESS
        if (!wd_open) wd_res = 0x80;
        else if (wd_find()){
            wd_res = 0x01;
            wd_bb[0] = wd_trk; wd_bb[1] = 0; wd_bb[2] = wd_sec; wd_bb[3] = 0; wd_bb[4] = 0x81; wd_bb[5] = 0x82;
            wd_cnt = 0;
            if (++wd_sec > SECS) wd_sec = 1;
            if (wd_mode & 0x08){ for (int i = 0; i < 6; i++) rb_put(wd_bb[i]); wd_cnt = 6; wd_to = 50; }
            wd_stat = W_HEAD; wd_res |= 0x02;
        } else { wd_res = 0x10; wd_ir = 1; }
    } else if (c == 0xD0){ wd_res = 0; wd_stat = W_IDLE; wd_ir = 1; }   // FORCE INT
    wd_tmo = 0;
}
static void wd_sel(int num){
    if (wd_open != num){
        if (wd_open) wd_flush(wd_open - 1);
        wd_open = (num && drv[num - 1].img) ? num : 0;
    }
}
static void wd_3212(int v){
#ifdef TNS_DEBUG
    fprintf(stderr, "[WD] 3212 %02X\n", v);
#endif
    if (!(v & 0x04)) wd_reset();
    switch (v & 0x6A){ case 0x40: wd_sel(1); break; case 0x20: wd_sel(2); break; case 0x08: wd_sel(3); break; case 0x02: wd_sel(4); break; default: wd_sel(0); }
}
static int wd_get_res(void){ wd_ir = 0; wd_state('S'); return wd_res; }
static void wd_set_dat(int v){ wd_dat = v; if (wd_stat == W_WRITE && wd_cnt < BPS) wd_bb[wd_cnt] = v; wd_cnt++; wd_state('W'); }
static int wd_get_dat(void){ wd_dat = wd_bb[wd_cnt & 1023]; wd_cnt++; wd_state('R'); return wd_dat; }

// ---------------- pamet ----------------
static inline int page_ok(int p){ return p < 32 || (!sc && p >= 112 && p < 120); }
static inline int pread(int a){
    a &= 0xFFFFF;
    int p = a >> 13;
    if (p == 0 && boot) return (a & 0x1FFF) < 512 ? (sc ? tns_boot_sc : tns_boot_gc)[a & 0x1FF] : 0;
    return page_ok(p) ? phys[a] : 0xFF;
}
static inline void pwrite(int a, int v){ a &= 0xFFFFF; if (page_ok(a >> 13)) phys[a] = v; }
static inline void delay_map(void){
    mape[3] = mape[2]; mape[2] = mape[1]; mape[1] = mape[0];
    pfle[3] = pfle[2]; pfle[2] = pfle[1]; pfle[1] = pfle[0];
    pflp = !pflp;
}
static inline int maddr(int a){ return mape[3] ? ((a & 0x1FFF) | map[mapp][a >> 13]) : a; }
static int test_int(int port){
    switch (port & 0xFF){
        case 0x2D: if (sc) return 0; { int t = g_ir; g_ir = 0; return t; }
        case 0x2F: return sc ? 0 : key_pressed;
        case 0x61: return wd_ir;
        case 0xB1: if (!sc) return 0; { int t = itk_ir; itk_ir = 0; return t; }
        case 0xB9: return sc ? key_pressed : 0;
    }
    return 0;
}
static int tns_fetch(int a){
    tick_add(4);
    if (runap){
        ap = ((ap + 2) & 0xFE) | 1;
        if ((test_int(ap) & 1) && mask[ap >> 1]){ runap = 0; int_line = 1; zm_stop = 1; }
    }
    int op = pread(maddr(a));
    if (fdcsync){ fdcsync = 0; op = 0; }
    delay_map();
    return op;
}
static int tns_rd(int a){
    tick_add(3);
    int ad = !pfle[3] ? maddr(a) : (a | (pflp ? pfr : pfw));
    int v = pread(ad);
    delay_map();
    return v;
}
static void tns_wr(int a, int v){
    tick_add(3);
    int ad = !pfle[3] ? maddr(a) : (a | (pflp ? pfr : pfw));
    pwrite(ad, v);
    delay_map();
}
static int tns_in(int port){
    tick_add(4);
    memset(pfle, 0, sizeof(pfle));
    delay_map();
    switch (port & 0xFF){
        case 0x2C: if (sc) return 0; g_ir = 0; return 0;
        case 0x2D: if (sc) return 0; { int t = g_ir; g_ir = 0; return t; }
        case 0x2E: if (sc) return 0;
#ifdef TNS_DEBUG
            fprintf(stderr, "[KEY] cteni %02X pc %04X\n", key_code, cpu.pc);
#endif
            key_pressed = 0; return key_code;
        case 0x2F: return sc ? 0 : key_pressed;
        case 0x3A: return 0;
        case 0x59: case 0x5A: case 0x5B: return 0;
        case 0x5C: return map[(port & 0x1000) ? 1 : 0][(port & 0xE000) >> 13] >> 12;
        case 0x5E: return (mape[0] ? 0x80 : 0) | (mapa ? 2 : 0) | (mapp == 1 ? 1 : 0);
        case 0x60: return wd_get_res();
        case 0x62: return wd_trk;
        case 0x64: return wd_sec;
        case 0x66: return wd_get_dat();
        case 0x68: return 0xFF;
        case 0x6A: return (wd_mode & 0x08) ? rb_get() : 0;
        case 0x61: return wd_ir;
        case 0xB0: if (sc) itk_ir = 0; return 0;
        case 0xB1: if (!sc) return 0; { int t = itk_ir; itk_ir = 0; return t; }
        case 0xB8: if (!sc) return 0; key_pressed = 0; return key_code;
        case 0xB9: if (!sc) return 0; return key_pressed | (tick - frame_t0 < 1000 ? 2 : 0);
    }
    return (port & 1) ? (mask[ap >> 1] ? 0x08 : 0) : 0;
}
static void tns_out(int port, int v, int elapsed){
    (void)elapsed;
    tick_add(4);
    v &= 0xFF;
    boot = 0;
    runap = 1;
    if (port & 1){ mask[(port & 0xFF) >> 1] = v & 1;
#ifdef TNS_DEBUG
        static int lastm[128]; if (lastm[(port & 0xFF) >> 1] != (v & 1) + 1){ lastm[(port & 0xFF) >> 1] = (v & 1) + 1; fprintf(stderr, "[MASK] %02X = %d pc %04X\n", port & 0xFF, v & 1, cpu.pc); }
#endif
    }
    switch (port & 0xFF){
        case 0x0E: mape[0] = !mape[0]; break;
        case 0x2C: if (!sc){ g_ir = 0; g_mode = v; } break;
        case 0xB0: if (sc){ g_ir = 0; g_mode = v; } break;
        case 0x3A: pfr = (v & 0x0F) << 16; pfw = (v & 0xF0) << 12; pflp = 0; pfle[0] = 1; break;
        case 0x5C: map[(port & 0x1000) ? 1 : 0][(port & 0xE000) >> 13] = (v & 0xFE) << 12; break;
        case 0x5E: mapp = v & 1; mapa = (v & 2) != 0; break;
        case 0x60: wd_cmd(v); break;
        case 0x62: wd_trk = v; break;
        case 0x64: wd_sec = v; break;
        case 0x66: wd_set_dat(v); break;
        case 0x68: wd_3212(v); break;
        case 0x6A: if (wd_mode & 0x08) rb_put(v); break;
        case 0x6C: fdcsync = 1; break;
        case 0x6E: wd_mode = v; if (!(v & 1)) rb_reset(); break;
    }
    delay_map();
}
// vektor IM2: potvrzeni preruseni (vypne mapovani, pokud mapa == 0), cteni fyzicky bez mapovani
static int tns_rd_int(int addr){
    tick_add(6);
    if (!mapa) memset(mape, 0, sizeof(mape));
    memset(pfle, 0, sizeof(pfle));
    int_line = 0; zm_stop = 0;
    addr |= ap & 0xFE;
    return pread(addr & 0xFFFF) | (pread((addr + 1) & 0xFFFF) << 8);
}

// ---------------- stroj ----------------
static void load_builtin(int d, int which){
    const unsigned char *Z = which ? tns_disk_testy_z : tns_disk_demo_z;
    unsigned ZL = which ? tns_disk_testy_z_len : tns_disk_demo_z_len;
    if (!drv[d].img) drv[d].img = malloc(DSIZE);
    if (!drv[d].img) return;
    memset(drv[d].img, 0xE5, DSIZE);
    if (!ZL || cr_inflate(Z, ZL, drv[d].img, DSIZE) < 0){ snprintf(g_status, sizeof(g_status), "Disketa neni zabudovana: vloz .8sd"); }
    drv[d].path[0] = 0; drv[d].dirty = 0;
}
static int load_file_disk(int d, const char *path){
    uint8_t *b = malloc(DSIZE);
    if (!b) return 0;
    memset(b, 0xE5, DSIZE);
    int n = cr_load_file(path, b, DSIZE);
    if (n <= 0){ free(b); return 0; }
    free(drv[d].img); drv[d].img = b;
    snprintf(drv[d].path, sizeof(drv[d].path), "%s", path); drv[d].dirty = 0;
    return 1;
}
static void tns_bus(void){
    zm.rd = tns_rd; zm.rdop = NULL; zm.wr = tns_wr; zm.fetch = tns_fetch; zm.in = tns_in; zm.out = tns_out; zm.rd_int = tns_rd_int; zm_stop = 0;
}
static void tns_reset(void){
    if (!phys) phys = malloc(1 << 20);
    // "spinava" RAM po zapnuti: stridave 128 B nul a 128 B FF (jako Memory.reset)
    int c = 0, a = 0;
    for (int i = 0; i < (1 << 20); i++){ phys[i] = c; a = (a + 1) & 0x7F; if (!a) c ^= 0xFF; }
    boot = 1; fdcsync = 0; runap = 0; ap = 0; pfr = pfw = 0; mapp = 0; mapa = 0; pflp = 0; int_line = 0;
    memset(mape, 0, sizeof(mape)); memset(pfle, 0, sizeof(pfle)); memset(map, 0, sizeof(map)); memset(mask, 0, sizeof(mask));
    tick = 0; key_code = 0; key_pressed = 0; g_mode = 0; g_ir = 0; itk_ir = 0; frame_t0 = 0;
    if (wd_open) wd_flush(wd_open - 1);
    wd_open = 0; wd_mode = 0; wd_to = 0; wd_reset(); rb_reset();
    tns_bus();
    Z80Reset(&cpu); halted = 0;
}
static void tns_start(int o, const char *media){
    // volby: 0 = disketa demo v A (testy v B), 1 = naopak. Varianta SC (ITK) je v jadre pripravena,
    // ale prilozene diskety SC (TNS1/TNS2) patri jinemu modelu, proto se zatim nenabizi.
    opt_disk = o & 1;
    sc = 0;
    g_status[0] = 0;
    load_builtin(0, opt_disk);
    load_builtin(1, !opt_disk);
    if (media && media[0] != ':'){
        if (load_file_disk(0, media)) snprintf(g_status, sizeof(g_status), "Disk A ze souboru");
    }
    tns_reset();
    autoboot = 1;
}
static void run_ticks(long long target){
    while (tick < target){
        if (int_line && cpu.iff1){
            if (halted){ halted = 0; }
            tick_add(7);
#ifdef TNS_DEBUG
            { static int n; if (n++ < 40 || (ap == 0x2F)) fprintf(stderr, "[INT] ap %02X pc %04X im %d i %02X\n", ap, cpu.pc, cpu.im, cpu.i); }
#endif
            Z80Interrupt(&cpu, 0, NULL);
            continue;
        }
        if (halted){ tns_fetch((cpu.pc - 1) & 0xFFFF); continue; }   // HALT = opakovane cteni operacniho kodu
        zm_stop = int_line && cpu.iff1;
        Z80Emulate(&cpu, 4000, NULL);
        if (cpu.status == Z80_STATUS_HALT) halted = 1;
        zm_stop = 0;
    }
}
static void paint(void);
static void tns_frame(void){
    if (autoboot){                                   // boot ROM: F = disketa, 0 = jednotka A
        autoboot++;
        if (autoboot == 30){ key_code = sc ? 'S' : 'F'; key_pressed = 1; }
        if (autoboot == 40){ key_code = '0'; key_pressed = 1; autoboot = 0;
            if (!strstr(g_status, "neni")) snprintf(g_status, sizeof(g_status), "CP/M GC: disk A, B"); }
    }
    if (sc) itk_ir = 1; else g_ir = 1;               // VSYNC
    frame_t0 = tick;
    run_ticks(frame_t0 + T_FRAME);
    paint();
}
static const uint16_t *tns_video(void){ return vbuf; }
static void tns_audio(short *out, int n){ memset(out, 0, n * sizeof(short)); }

// ---------------- obraz ----------------
static uint16_t pal16[16];
static void paint(void){
    static const uint32_t PAL[16] = { 0x000000, 0x000000, 0x0000cc, 0x0000ff, 0xcc0000, 0xff0000, 0xcc00cc, 0xff00ff,
                                      0x00cc00, 0x00ff00, 0x00cccc, 0x00ffff, 0xcccc00, 0xffff00, 0xcccccc, 0xffffff };
    if (!pal16[15]) for (int i = 0; i < 16; i++) pal16[i] = cr_rgb(PAL[i] >> 16, (PAL[i] >> 8) & 255, PAL[i] & 255);
    if (sc){
        // ITK: 64x16 znaku 6x12 z FC00 (fyzicka stranka 0) -> 384x192, zmenseno na 320 (OR), svisle na stred
        static uint8_t line[384];
        uint16_t on = cr_rgb(0, 255, 0);
        for (int y = 0; y < H; y++){
            uint16_t *o = vbuf + y * W;
            int yy = y - 32;
            if (yy < 0 || yy >= 192){ memset(o, 0, W * 2); continue; }
            int row = yy / 12, ln = yy % 12;
            for (int x = 0; x < 64; x++){
                int ch = pread(0xFC00 + row * 64 + x);
                int b = tns_chars_itk[(ch * 12 + ln) % 3072];
                for (int k = 0; k < 6; k++) line[x * 6 + k] = (b >> (5 - k)) & 1;
            }
#ifdef CR_PC
            for (int x = 0; x < W; x++){ int s = x - (W - 384) / 2; o[x] = (s >= 0 && s < 384 && line[s]) ? on : 0; }
            continue;
#endif
            for (int x = 0; x < W; x++){
                int a = x * 384 / W, e = (x + 1) * 384 / W, v = 0;
                for (int k = a; k < e; k++) v |= line[k];
                o[x] = v ? on : 0;
            }
        }
        return;
    }
    const uint8_t *vr = phys + 0xE0000;
    static uint8_t col[512], ink[512];
    for (int y = 0; y < 256; y++){
        if (g_mode & 0x04){                                  // text 64x21, znak 8x12
            int adr = (g_mode & 0x08) ? 0x7580 : 0xF580;
            int row = y / 12, ln = y % 12;
            if (row >= 21){ memset(col, 0, 512); memset(ink, 0, 512); }
            else for (int x = 0; x < 64; x++){
                int a = (adr + (row * 64 + x) * 2) & 0xFFFF;
                int at = vr[a], ch = vr[(a + 1) & 0xFFFF];
                int b = tns_chars[((ch << 4) + 12 - 1 - ln) & 0xFFF];
                for (int k = 0; k < 8; k++){ int on = (b >> (7 - k)) & 1; ink[x * 8 + k] = on; col[x * 8 + k] = on ? at >> 4 : at & 15; }
            }
        } else if (!(g_mode & 0x02)){                         // 512x256, barva po bajtu
            int adr = ((g_mode & 0x08) ? 0x0000 : 0x8000) + y * 128;
            for (int x = 0; x < 64; x++){
                int at = vr[(adr + x * 2) & 0xFFFF], bd = vr[(adr + x * 2 + 1) & 0xFFFF];
                for (int k = 0; k < 8; k++){ int on = (bd >> (7 - k)) & 1; ink[x * 8 + k] = on; col[x * 8 + k] = on ? at >> 4 : at & 15; }
            }
        } else {                                              // 128x256, 16 barev
            int adr = ((g_mode & 0x08) ? 0x0000 : 0x8000) + y * 128;
            for (int x = 0; x < 128; x++){
                int d = vr[(adr + x) & 0xFFFF];
                col[x * 4] = col[x * 4 + 1] = d & 15; col[x * 4 + 2] = col[x * 4 + 3] = d >> 4;
                ink[x * 4] = ink[x * 4 + 1] = ink[x * 4 + 2] = ink[x * 4 + 3] = 0;
            }
        }
        // 512 -> 320: kdyz je v useku inkoust, bere se jeho barva (tenke cary a pismo nezmizi)
        uint16_t *o = vbuf + y * W;
        for (int x = 0; x < W; x++){
            int a = x * 512 / W, b = (x + 1) * 512 / W, c = col[a];
            for (int k = a; k < b; k++) if (ink[k]){ c = col[k]; break; }
            o[x] = pal16[c];
        }
    }
}

// ---------------- klavesnice ----------------
// kod: znak (pismena male, SHIFT velke); 0x100 SHIFT, 0x200 CTRL
static const CrKey KEYS[] = {
    {0,0,1,"1",'1'},{0,1,1,"2",'2'},{0,2,1,"3",'3'},{0,3,1,"4",'4'},{0,4,1,"5",'5'},{0,5,1,"6",'6'},
    {0,6,1,"7",'7'},{0,7,1,"8",'8'},{0,8,1,"9",'9'},{0,9,1,"0",'0'},{0,10,1,"-",'-'},{0,11,1,"=",'='},
    {1,0,1,"Q",'q'},{1,1,1,"W",'w'},{1,2,1,"E",'e'},{1,3,1,"R",'r'},{1,4,1,"T",'t'},{1,5,1,"Y",'y'},
    {1,6,1,"U",'u'},{1,7,1,"I",'i'},{1,8,1,"O",'o'},{1,9,1,"P",'p'},{1,10,1,"[",'['},{1,11,1,"]",']'},
    {2,0,1,"A",'a'},{2,1,1,"S",'s'},{2,2,1,"D",'d'},{2,3,1,"F",'f'},{2,4,1,"G",'g'},{2,5,1,"H",'h'},
    {2,6,1,"J",'j'},{2,7,1,"K",'k'},{2,8,1,"L",'l'},{2,9,1,";",';'},{2,10,1,"'",'\''},{2,11,1,"ENT",13},
    {3,0,1,"Z",'z'},{3,1,1,"X",'x'},{3,2,1,"C",'c'},{3,3,1,"V",'v'},{3,4,1,"B",'b'},{3,5,1,"N",'n'},
    {3,6,1,"M",'m'},{3,7,1,",",','},{3,8,1,".",'.'},{3,9,1,"/",'/'},{3,10,1,"BS",8},{3,11,1,"TAB",9},
    {4,0,2,"SHF",0x100,1},{4,2,2,"CTL",0x200,1},{4,4,4,"SPACE",' '},{4,8,1,"STA",1},{4,9,1,"STO",4},{4,10,1,"ANO",6},{4,11,1,"NE",21},
    {5,0,1,"<",0x1008},{5,1,1,">",0x101A},{5,2,1,"^",0x1018},{5,3,1,"v",0x100A},{5,4,1,"F1",128},{5,5,1,"F2",129},
    {5,6,1,"F3",130},{5,7,1,"F4",131},{5,8,1,"F5",132},{5,9,1,"F6",133},{5,10,1,"F7",134},{5,11,1,"F8",135},
};
#define NK ((int)(sizeof(KEYS) / sizeof(KEYS[0])))
static int find_code(int c){ for (int i = 0; i < NK; i++) if (KEYS[i].code == c) return i; return -1; }
static int code_with_mods(int c, int sh, int ct){
    if (c & 0x1000) return c & 0xFF;                  // sipky: pevny kod
    if (c >= 'a' && c <= 'z'){ if (ct) return c & 0x1F; return sh ? c - 32 : c; }
    if (sh){
        static const char *from = "1234567890-=[];',./", *to = "!@#$%^&*()_+{}:\"<>?";
        const char *p = strchr(from, c); if (p) return to[p - from];
    }
    return c;
}
static void tns_keys(const uint8_t *down, int joy){
    static int prev = -1, hold = 0;
    int sh = 0, ct = 0, cur = -1;
    for (int i = 0; i < NK; i++) if (down[i]){
        int c = KEYS[i].code;
        if (c == 0x100) sh = 1; else if (c == 0x200) ct = 1; else cur = c;
    }
    if (cur < 0){
        if (joy & 1) cur = 0x101A; else if (joy & 2) cur = 0x1008; else if (joy & 4) cur = 0x100A; else if (joy & 8) cur = 0x1018;
        else if (joy & 16) cur = ' ';
    }
    if (cur >= 0){
        // stisk = kod znaku + priznak (preruseni z portu 2F); drzeni = autorepeat
        if (cur != prev){ key_code = code_with_mods(cur, sh, ct); key_pressed = 1; hold = 0; }
        else if (++hold > 25 && (hold & 3) == 0){ key_code = code_with_mods(cur, sh, ct); key_pressed = 1; }
    }
    prev = cur;
}
static int tns_otg(int code){
    switch (code){
        case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return find_code(0x100);
        case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return find_code(0x200);
        case KEY_SPACE: return find_code(' ');
        case KEY_ENTER: case KEY_KPENTER: return find_code(13);
        case KEY_BACKSPACE: return find_code(8);
        case KEY_TAB: return find_code(9);
        case KEY_HOME: return find_code(1);
        case KEY_END: return find_code(4);
        case KEY_PAGEUP: return find_code(6);
        case KEY_PAGEDOWN: return find_code(21);
        case KEY_LEFT: return find_code(0x1008);
        case KEY_RIGHT: return find_code(0x101A);
        case KEY_UP: return find_code(0x1018);
        case KEY_DOWN: return find_code(0x100A);
        case KEY_MINUS: return find_code('-');
        case KEY_EQUAL: return find_code('=');
        case KEY_LEFTBRACE: return find_code('[');
        case KEY_RIGHTBRACE: return find_code(']');
        case KEY_SEMICOLON: return find_code(';');
        case KEY_APOSTROPHE: return find_code('\'');
        case KEY_COMMA: return find_code(',');
        case KEY_DOT: return find_code('.');
        case KEY_SLASH: return find_code('/');
    }
    if (code >= KEY_F1 && code <= KEY_F8) return find_code(128 + code - KEY_F1);
    static const char row1[] = "qwertyuiop", row2[] = "asdfghjkl", row3[] = "zxcvbnm";
    int ch = 0;
    if (code >= KEY_1 && code <= KEY_9) ch = '1' + code - KEY_1;
    else if (code == KEY_0) ch = '0';
    else if (code >= KEY_Q && code <= KEY_P) ch = row1[code - KEY_Q];
    else if (code >= KEY_A && code <= KEY_L) ch = row2[code - KEY_A];
    else if (code >= KEY_Z && code <= KEY_M) ch = row3[code - KEY_Z];
    return ch ? find_code(ch) : -1;
}
static const char *tns_opt_name(int i){
    return (i & 1) ? "CP/M GC: disk testy" : "CP/M GC: disk demo";
}
static int tns_media(const char *path){
    // vlozit disketu do mechaniky B
    if (wd_open == 2) wd_flush(1);
    if (!load_file_disk(1, path)) return 0;
    snprintf(g_status, sizeof(g_status), "Disketa v mechanice B (1)");
    return 1;
}
static int tns_save(const char *path){ (void)path; return 0; }
static int tns_load(const char *path){ (void)path; return 0; }
static const char *tns_status(void){ return g_status[0] ? g_status : NULL; }

const Machine m_tns = {
    .name = "TNS GC", .id = "tns", .exts = ".8sd.img",
    .w = W, .h = H,
    .keys = KEYS, .nkeys = NK, .kb_rows = 6, .kb_cols = 12,
    .key_enter = 35, .key_space = 50,
    .otg_key = tns_otg,
    .opt_title = "Disk A", .opt_count = 2, .opt_name = tns_opt_name,
    .start = tns_start, .reset = tns_reset, .frame = tns_frame, .keys_apply = tns_keys,
    .video = tns_video, .audio = tns_audio, .save_state = tns_save, .load_state = tns_load,
    .media_insert = tns_media, .status = tns_status,
    .help1 = "START=Home STOP=End ANO/NE=PgUp/Dn", .help2 = "Disketa .8sd: do B v pauze",
};
#ifdef TNS_DEBUG
void tns_dbg_dump(int from, int n){
    fprintf(stderr, "mape %d%d%d%d mapp %d map0:", mape[0], mape[1], mape[2], mape[3], mapp);
    for (int i = 0; i < 8; i++) fprintf(stderr, " %05X", map[0][i]);
    fprintf(stderr, "\n");
    for (int i = 0; i < n; i++){ if (!(i & 15)) fprintf(stderr, "\n%04X:", from + i); fprintf(stderr, " %02X", pread(maddr(from + i))); }
    fprintf(stderr, "\n");
}
#endif
