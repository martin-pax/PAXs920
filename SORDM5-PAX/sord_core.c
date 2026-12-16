// sord_core.c — jadro emulatoru SORD M5 v C pro PAX (a test na PC).
// Logika stroje je prevedena z JS emulatoru sordm5 (MIT, viz LICENSE.sordm5-js a THIRD_PARTY.sordm5-js.md):
//   pamet (SordMemory.js), Z80 CTC s daisy chain (Z80CTC.js), TMS9918A (TMS9918.js, podle vrEmuTms9918),
//   SN76489 (SN76489.js), klavesnice $30-$36 a joystick $37 (SordKeyboard.js, SordJoystick.js), ramec SordMachine.js.
// CPU = z80emu (Lin Ke-Fong, volna licence), stejne jako PMI-80.
//
// Zapojeni (MAME m5.cpp): CTC $00-$03 (CK3 = VDP INT), VDP $10/$11, PSG $20-$2F, klavesnice $30-$36 (zrcadleno
// $38-$3E), joystick $37/$3F. Pamet: monitor ROM $0000-$1FFF, cartridge od $2000, za ni RAM az do $FFFF.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "z80emu.h"
#include "sord_core.h"

extern const unsigned char sord_monitor_rom[8192];

#define CPU_HZ   3579545
#define FPS      50
#define FRAME_CYCLES (CPU_HZ / FPS)

unsigned char sord_mem[65536];
int sord_ram_start = 0x2000;
static int g_cart_size = 0;           // zarovnano na 2 KB
static Z80_STATE cpu;
static int g_halted = 0;
static uint8_t g_krow[7], g_joy;

// =============================== Z80 CTC ===============================
typedef struct {
    int ie, counter, prescaler, ext_trig, wait_const;
    int tconst, period, remaining, running;
    int pending, ius;
} CtcCh;
static CtcCh ctc[4];
static int ctc_vector;

static void ctc_reset(void){ memset(ctc, 0, sizeof(ctc)); for (int i = 0; i < 4; i++) ctc[i].prescaler = 16; ctc_vector = 0; }
static void ctc_raise(CtcCh *c){ c->pending = 1; }
static void ctc_write(int ch, int v){
    CtcCh *c = &ctc[ch & 3];
    v &= 0xFF;
    if (c->wait_const){
        c->tconst = v ? v : 256;
        c->wait_const = 0;
        if (c->counter){ c->period = c->remaining = c->tconst; c->running = 1; return; }
        c->period = c->prescaler * c->tconst;
        c->remaining = c->period;
        c->running = !c->ext_trig;
        return;
    }
    if (!(v & 1)){ if ((ch & 3) == 0) ctc_vector = v & 0xF8; return; }
    c->ie = (v & 0x80) != 0;
    c->counter = (v & 0x40) != 0;
    c->prescaler = (v & 0x20) ? 256 : 16;
    c->ext_trig = (v & 0x08) != 0;
    c->wait_const = (v & 0x04) != 0;
    if (v & 0x02){ c->running = 0; c->remaining = 0; c->pending = 0; c->ius = 0; }
}
static int ctc_read(int ch){
    CtcCh *c = &ctc[ch & 3];
    if (c->period <= 0) return 0;
    if (c->counter) return c->remaining & 0xFF;
    if (!c->running) return 0;
    int v = (c->remaining + c->prescaler - 1) / c->prescaler;
    return (v < 1 ? 1 : v) & 0xFF;
}
static void ctc_tick(int cycles){
    for (int i = 0; i < 4; i++){
        CtcCh *c = &ctc[i];
        if (!c->running || c->counter || c->period <= 0) continue;
        c->remaining -= cycles;
        while (c->remaining <= 0){ c->remaining += c->period; if (c->ie) ctc_raise(c); }
    }
}
// za kolik taktu nejdriv vznikne preruseni od casovace (aby CPU nebezelo pres nej)
static int ctc_next_event(void){
    int n = 1 << 30;
    for (int i = 0; i < 4; i++){
        CtcCh *c = &ctc[i];
        if (c->running && !c->counter && c->period > 0 && c->ie && c->remaining < n) n = c->remaining;
    }
    return n < 1 ? 1 : n;
}
static void ctc_trigger(int ch){
    CtcCh *c = &ctc[ch & 3];
    if (c->counter){
        if (c->tconst <= 0 || !c->running) return;
        if (c->remaining <= 0) c->remaining = c->period;
        if (--c->remaining <= 0){ c->remaining = c->period; if (c->ie) ctc_raise(c); }
        return;
    }
    if (c->ext_trig && !c->running && c->period > 0){ c->running = 1; c->remaining = c->period; }
}
static int ctc_pending(void){       // kanal, ktery daisy chain pusti, nebo -1
    int top = 4;
    for (int i = 0; i < 4; i++) if (ctc[i].ius){ top = i; break; }
    for (int i = 0; i < top; i++) if (ctc[i].pending) return i;
    return -1;
}
static int ctc_any_pending(void){ return ctc[0].pending | ctc[1].pending | ctc[2].pending | ctc[3].pending; }
static void ctc_reti(void){ for (int i = 0; i < 4; i++) if (ctc[i].ius){ ctc[i].ius = 0; return; } }

// =============================== TMS9918A ===============================
static uint8_t vram[0x4000], vreg[8];
static int vstatus, vaddr, vlatch, vfirst, vreadahead;
static uint8_t g_vbuf[256 * 192];

static void vdp_reset(void){
    memset(vreg, 0, sizeof(vreg));
    vstatus = vaddr = vlatch = vfirst = vreadahead = 0;
    memset(g_vbuf, 0, sizeof(g_vbuf));
}
static void vdp_write_ctrl(int v){
    v &= 0xFF;
    if (!vlatch){ vfirst = v; vlatch = 1; return; }
    if (v & 0x80) vreg[v & 7] = vfirst;
    else {
        vaddr = (vfirst | ((v & 0x3F) << 8)) & 0x3FFF;
        if (!(v & 0x40)){ vreadahead = vram[vaddr]; vaddr = (vaddr + 1) & 0x3FFF; }
    }
    vlatch = 0;
}
static void vdp_write_data(int v){
    vlatch = 0; vreadahead = v & 0xFF;
    vram[vaddr] = v; vaddr = (vaddr + 1) & 0x3FFF;
}
static int vdp_read_data(void){
    vlatch = 0;
    int v = vreadahead;
    vreadahead = vram[vaddr]; vaddr = (vaddr + 1) & 0x3FFF;
    return v;
}
static int vdp_read_status(void){ int v = vstatus; vstatus = 0; vlatch = 0; return v; }

static void vdp_render(void){
    int bg = vreg[7] & 15;
    uint8_t *fb = g_vbuf;
    memset(fb, bg, sizeof(g_vbuf));
    if (!(vreg[1] & 0x40)) return;                          // displej vypnut
    int m3 = vreg[0] & 2, m1 = vreg[1] & 0x10, m2 = vreg[1] & 0x08;
    int name = (vreg[2] & 0x0F) << 10;
#define RES(c) ((c) ? (c) : bg)
    if (m1){                                                // TEXT 40x24, 6 bodu
        int pat = (vreg[4] & 7) << 11, fg = RES(vreg[7] >> 4);
        for (int row = 0; row < 24; row++) for (int col = 0; col < 40; col++){
            int ch = vram[(name + row * 40 + col) & 0x3FFF];
            for (int py = 0; py < 8; py++){
                int p = vram[(pat + ch * 8 + py) & 0x3FFF];
                uint8_t *d = fb + (row * 8 + py) * 256 + 8 + col * 6;
                for (int px = 0; px < 6; px++) d[px] = (p & (0x80 >> px)) ? fg : bg;
            }
        }
        return;                                             // v textu nejsou sprity
    }
    if (m3){                                                // GRAPHICS II
        int pbase = (vreg[4] & 4) << 11, pmask = ((vreg[4] & 3) << 11) | 0x7FF;
        int cbase = (vreg[3] & 0x80) << 6, cmask = ((vreg[3] & 0x7F) << 6) | 0x3F;
        for (int row = 0; row < 24; row++) for (int col = 0; col < 32; col++){
            int ch = vram[(name + row * 32 + col) & 0x3FFF];
            int off0 = ((row >> 3) << 11) | (ch << 3);
            for (int py = 0; py < 8; py++){
                int off = off0 | py;
                int p = vram[pbase | (off & pmask)], c = vram[cbase | (off & cmask)];
                int fg = RES(c >> 4), b = RES(c & 15);
                uint8_t *d = fb + (row * 8 + py) * 256 + col * 8;
                for (int px = 0; px < 8; px++) d[px] = (p & (0x80 >> px)) ? fg : b;
            }
        }
    } else if (m2){                                         // MULTICOLOR
        int pat = (vreg[4] & 7) << 11;
        for (int row = 0; row < 24; row++) for (int col = 0; col < 32; col++){
            int ch = vram[(name + row * 32 + col) & 0x3FFF];
            for (int half = 0; half < 2; half++){
                int c = vram[(pat + ch * 8 + (row & 3) * 2 + half) & 0x3FFF];
                int l = RES(c >> 4), r = RES(c & 15);
                for (int py = 0; py < 4; py++){
                    uint8_t *d = fb + (row * 8 + half * 4 + py) * 256 + col * 8;
                    d[0] = d[1] = d[2] = d[3] = l; d[4] = d[5] = d[6] = d[7] = r;
                }
            }
        }
    } else {                                                // GRAPHICS I
        int pat = (vreg[4] & 7) << 11, col_t = vreg[3] << 6;
        for (int row = 0; row < 24; row++) for (int col = 0; col < 32; col++){
            int ch = vram[(name + row * 32 + col) & 0x3FFF];
            int c = vram[(col_t + (ch >> 3)) & 0x3FFF];
            int fg = RES(c >> 4), b = RES(c & 15);
            for (int py = 0; py < 8; py++){
                int p = vram[(pat + ch * 8 + py) & 0x3FFF];
                uint8_t *d = fb + (row * 8 + py) * 256 + col * 8;
                for (int px = 0; px < 8; px++) d[px] = (p & (0x80 >> px)) ? fg : b;
            }
        }
    }
#undef RES
    // ---- sprity: max 4 na radek, 5. sprite + kolize do statusu ----
    int sat = (vreg[5] & 0x7F) << 7, spat = (vreg[6] & 7) << 11;
    int size = (vreg[1] & 2) ? 16 : 8, mag = (vreg[1] & 1) ? 2 : 1, dsize = size * mag;
    int sy[32], sx[32], sp[32], sc[32], ns = 0, last = 31;
    for (int i = 0; i < 32; i++){
        int a = sat + i * 4;
        int y = vram[a & 0x3FFF];
        if (y == 0xD0){ last = i; break; }
        y += 1; if (y >= 0xE1) y -= 0x100;
        int x = vram[(a + 1) & 0x3FFF], p = vram[(a + 2) & 0x3FFF], c = vram[(a + 3) & 0x3FFF];
        if (c & 0x80) x -= 32;
        if (size == 16) p &= 0xFC;
        sy[ns] = y; sx[ns] = x; sp[ns] = spat + p * 8; sc[ns] = c & 15; ns++;
    }
    for (int line = 0; line < 192; line++){
        int vis[4], nv = 0;
        for (int i = 0; i < ns; i++){
            if (line < sy[i] || line >= sy[i] + dsize) continue;
            if (nv == 4){ if (!(vstatus & 0x40)) vstatus = (vstatus & 0xA0) | 0x40 | i; break; }
            vis[nv++] = i;
        }
        uint8_t occ[256 + 64]; int use_occ = nv > 1 && !(vstatus & 0x20);
        if (use_occ) memset(occ, 0, sizeof(occ));
        for (int k = nv - 1; k >= 0; k--){
            int i = vis[k];
            int srcy = (line - sy[i]) / mag, ty = srcy >> 3, r = srcy & 7;
            for (int srcx = 0; srcx < size; srcx++){
                int tx = srcx >> 3;
                int pb = vram[(sp[i] + (size == 16 ? (tx * 2 + ty) * 8 : 0) + r) & 0x3FFF];
                if (!(pb & (0x80 >> (srcx & 7)))) continue;
                for (int dx = 0; dx < mag; dx++){
                    int x = sx[i] + srcx * mag + dx;
                    if (use_occ && x >= -32 && x < 256 + 32){ if (occ[x + 32]) vstatus |= 0x20; occ[x + 32] = 1; }
                    if (sc[i] && x >= 0 && x < 256) fb[line * 256 + x] = sc[i];
                }
            }
        }
    }
    if (!(vstatus & 0x40)) vstatus = (vstatus & 0xE0) | (last & 0x1F);
}

// =============================== SN76489 ===============================
static int psg_reg[8], psg_latch;
static uint32_t psg_phase[3];
static uint64_t psg_noise_phase;      // 32.32 pevna carka
static uint32_t psg_lfsr;
static int psg_rate = 32000;
static int psg_vol[16];

static void psg_reset(void){
    memset(psg_reg, 0, sizeof(psg_reg));
    psg_reg[1] = psg_reg[3] = psg_reg[5] = psg_reg[7] = 15;
    psg_latch = 0; psg_phase[0] = psg_phase[1] = psg_phase[2] = 0; psg_noise_phase = 0; psg_lfsr = 0x10000;
}
static void psg_write(int v){
    v &= 0xFF;
    if (v & 0x80){
        int r = psg_latch = (v >> 4) & 7;
        if (r == 0 || r == 2 || r == 4) psg_reg[r] = (psg_reg[r] & 0x3F0) | (v & 15);
        else if (r == 6) psg_reg[r] = v & 7;
        else psg_reg[r] = v & 15;
    } else {
        int r = psg_latch;
        if (r == 0 || r == 2 || r == 4) psg_reg[r] = (psg_reg[r] & 15) | ((v & 0x3F) << 4);
        else if (r == 6) psg_reg[r] = v & 7;
        else psg_reg[r] = v & 15;
    }
    if (psg_latch == 6){ psg_lfsr = 0x10000; psg_noise_phase = 0; }
}
// krok faze pro frekvenci f = CPU_HZ / div (32bit fazovy akumulator)
static uint64_t psg_step(uint32_t div){ return ((uint64_t)CPU_HZ << 32) / ((uint64_t)div * psg_rate); }

int sord_audio(short *out, int n){
    uint32_t st[3]; int amp[3];
    for (int c = 0; c < 3; c++){
        int p = psg_reg[c * 2] & 0x3FF; if (!p) p = 0x400;
        uint32_t div = 32u * p;
        int ultra = (uint64_t)CPU_HZ >= (uint64_t)div * psg_rate / 2;    // nad Nyquistem: nemichat
        st[c] = (uint32_t)psg_step(div);
        amp[c] = ultra ? 0 : psg_vol[psg_reg[c * 2 + 1] & 15];
    }
    int nr = psg_reg[6] & 3;
    uint64_t nstep;
    if (nr == 3){ int p = psg_reg[4] & 0x3FF; if (!p) p = 0x400; nstep = psg_step(32u * p); }
    else nstep = psg_step(512u << nr);
    int namp = psg_vol[psg_reg[7] & 15], white = psg_reg[6] & 4;
    for (int i = 0; i < n; i++){
        int m = 0;
        for (int c = 0; c < 3; c++){
            if (amp[c]) m += (psg_phase[c] < 0x80000000u) ? amp[c] : -amp[c];
            psg_phase[c] += st[c];
        }
        if (namp) m += (psg_lfsr & 1) ? namp : -namp;
        psg_noise_phase += nstep;
        int shifts = (int)(psg_noise_phase >> 32);                          // pocet posunu LFSR
        psg_noise_phase &= 0xFFFFFFFFu;
        while (shifts-- > 0){
            int t1 = (psg_lfsr >> 2) & 1, t2 = white ? (psg_lfsr >> 3) & 1 : 0;
            psg_lfsr >>= 1;
            if (t1 ^ t2) psg_lfsr |= 0x10000;
        }
        out[i] = m > 32767 ? 32767 : m < -32768 ? -32768 : m;
    }
    return n;
}

// =============================== I/O sbernice ===============================
int sord_io_in(int port){
    port &= 0xFF;
    if (port <= 0x03) return ctc_read(port);
    int p = port & 0xF7;
    if (p == 0x37) return g_joy;
    if (p >= 0x30 && p <= 0x36) return g_krow[p - 0x30];
    if (port == 0x10) return vdp_read_data();
    if (port == 0x11) return vdp_read_status();
    return 0xFF;
}
void sord_io_out(int port, int v){
    port &= 0xFF; v &= 0xFF;
    if (port <= 0x03){ ctc_write(port, v); return; }
    if (port >= 0x20 && port <= 0x2F){ psg_write(v); return; }
    if (port == 0x10) vdp_write_data(v);
    else if (port == 0x11) vdp_write_ctrl(v);
}

// =============================== stroj ===============================
void sord_init(int sample_rate){
    psg_rate = sample_rate > 0 ? sample_rate : 32000;
    // utlum 2 dB na krok (datasheet TI), 15 = ticho; zisk kanalu 0.25 jako JS
    static const int V[16] = { 8191, 6507, 5168, 4105, 3261, 2590, 2057, 1634, 1298, 1031, 819, 650, 517, 410, 326, 0 };
    memcpy(psg_vol, V, sizeof(V));
    memset(sord_mem, 0xFF, sizeof(sord_mem));
    memcpy(sord_mem, sord_monitor_rom, 8192);
    g_cart_size = 0;
    sord_ram_start = 0x2000;
    sord_reset();
}
void sord_reset(void){
    memset(sord_mem + sord_ram_start, 0, 0x10000 - sord_ram_start);
    Z80Reset(&cpu);
    g_halted = 0;
    ctc_reset(); vdp_reset(); psg_reset();
    memset(g_krow, 0, sizeof(g_krow)); g_joy = 0;
}
// cartridge od $2000 (zarovnani na 2 KB, zbytek 0xFF); path NULL = vyjmout. Vraci 1 = OK.
extern const unsigned char sord_cart_ondra[];
extern const unsigned sord_cart_ondra_len;
// path ":ondra" = vestavena cartridge Ondra mezi balvany
int sord_load_cart(const char *path){
    memset(sord_mem + 0x2000, 0, 0x10000 - 0x2000);
    g_cart_size = 0; sord_ram_start = 0x2000;
    if (path && !strcmp(path, ":ondra")){
        long mapped = (sord_cart_ondra_len + 0x7FF) & ~0x7FFL;
        memset(sord_mem + 0x2000, 0xFF, mapped);
        memcpy(sord_mem + 0x2000, sord_cart_ondra, sord_cart_ondra_len);
        g_cart_size = (int)mapped;
        sord_ram_start = 0x2000 + (int)mapped;
    } else if (path){
        FILE *f = fopen(path, "rb");
        if (!f) return 0;
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if (sz <= 0 || sz > 0xC000){ fclose(f); return 0; }
        long mapped = (sz + 0x7FF) & ~0x7FFL;
        memset(sord_mem + 0x2000, 0xFF, mapped);
        int ok = fread(sord_mem + 0x2000, 1, sz, f) == (size_t)sz;
        fclose(f);
        if (!ok){ memset(sord_mem + 0x2000, 0, 0xE000); return 0; }
        g_cart_size = (int)mapped;
        sord_ram_start = 0x2000 + (int)mapped;
    }
    sord_reset();
    return 1;
}
int sord_cart_size(void){ return g_cart_size; }

static int service_irq(void){
    int ch = ctc_pending();
    if (ch < 0 || !cpu.iff1) return 0;
    int c = Z80Interrupt(&cpu, (ctc_vector & 0xF8) | (ch << 1), NULL);
    ctc[ch].pending = 0; ctc[ch].ius = 1;
    g_halted = 0;
    return c;
}
void sord_frame(void){
    int cycles = 0;
    while (cycles < FRAME_CYCLES){
        int n = FRAME_CYCLES - cycles, e = ctc_next_event();
        if (e < n) n = e;
        if (ctc_any_pending() && !cpu.iff1 && n > 32) n = 32;   // ceka se na EI
        int el;
        if (g_halted) el = n;                                   // HALT: CPU spi do preruseni
        else {
            el = Z80Emulate(&cpu, n, NULL);
            if (cpu.status == Z80_STATUS_HALT) g_halted = 1;
            else if (cpu.status == Z80_STATUS_RETI) ctc_reti();
        }
        if (el < 1) el = 1;
        cycles += el;
        ctc_tick(el);
        int c = service_irq();
        if (c){ cycles += c; ctc_tick(c); }
    }
    vstatus |= 0x80;                                            // VBlank
    if (vreg[1] & 0x20){ ctc_trigger(3); int c = service_irq(); if (c) ctc_tick(c); }
    vdp_render();
}
const uint8_t *sord_video(void){ return g_vbuf; }
int sord_border(void){ return vreg[7] & 15; }
void sord_keys(const uint8_t rows[7]){ memcpy(g_krow, rows, 7); }
void sord_joy(int v){ g_joy = v & 0xFF; }

// =============================== stav (ulozit / nahrat) ===============================
#define STATE_MAGIC "SORDSTA1"
struct state_hdr {
    char magic[8];
    unsigned char regs[14]; unsigned short alt[4];
    int i, r, pc, iff1, iff2, im, halted, ram_start, cart_size;
    int vstatus, vaddr, vlatch, vfirst, vreadahead;
    int psg_reg[8], psg_latch;
    int ctc_vector;
    CtcCh ctc[4];
    uint8_t vreg[8];
};
int sord_save_state(const char *path){
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    struct state_hdr h; memset(&h, 0, sizeof(h));
    memcpy(h.magic, STATE_MAGIC, 8);
    memcpy(h.regs, cpu.registers.byte, 14); memcpy(h.alt, cpu.alternates, sizeof(h.alt));
    h.i = cpu.i; h.r = cpu.r; h.pc = cpu.pc; h.iff1 = cpu.iff1; h.iff2 = cpu.iff2; h.im = cpu.im;
    h.halted = g_halted; h.ram_start = sord_ram_start; h.cart_size = g_cart_size;
    h.vstatus = vstatus; h.vaddr = vaddr; h.vlatch = vlatch; h.vfirst = vfirst; h.vreadahead = vreadahead;
    memcpy(h.psg_reg, psg_reg, sizeof(psg_reg)); h.psg_latch = psg_latch;
    h.ctc_vector = ctc_vector; memcpy(h.ctc, ctc, sizeof(ctc)); memcpy(h.vreg, vreg, 8);
    int ok = fwrite(&h, sizeof(h), 1, f) == 1 && fwrite(sord_mem, 65536, 1, f) == 1 && fwrite(vram, sizeof(vram), 1, f) == 1;
    fclose(f);
    return ok;
}
int sord_load_state(const char *path){
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    struct state_hdr h;
    static unsigned char m[65536], v[0x4000];
    int ok = fread(&h, sizeof(h), 1, f) == 1 && !memcmp(h.magic, STATE_MAGIC, 8) &&
             fread(m, 65536, 1, f) == 1 && fread(v, sizeof(v), 1, f) == 1;
    fclose(f);
    if (!ok) return 0;
    memcpy(sord_mem, m, 65536); memcpy(vram, v, sizeof(vram));
    memcpy(cpu.registers.byte, h.regs, 14); memcpy(cpu.alternates, h.alt, sizeof(h.alt));
    cpu.i = h.i; cpu.r = h.r; cpu.pc = h.pc; cpu.iff1 = h.iff1; cpu.iff2 = h.iff2; cpu.im = h.im; cpu.status = 0;
    g_halted = h.halted; sord_ram_start = h.ram_start; g_cart_size = h.cart_size;
    vstatus = h.vstatus; vaddr = h.vaddr; vlatch = h.vlatch; vfirst = h.vfirst; vreadahead = h.vreadahead;
    memcpy(psg_reg, h.psg_reg, sizeof(psg_reg)); psg_latch = h.psg_latch;
    ctc_vector = h.ctc_vector; memcpy(ctc, h.ctc, sizeof(ctc)); memcpy(vreg, h.vreg, 8);
    return 1;
}
#ifdef SORD_DEBUG
void sord_dbg(void){ printf("pc=%04x halted=%d iff1=%d im=%d i=%02x vreg=%02x %02x %02x %02x %02x %02x %02x %02x ctc: vec=%02x", cpu.pc, g_halted, cpu.iff1, cpu.im, cpu.i,
 vreg[0],vreg[1],vreg[2],vreg[3],vreg[4],vreg[5],vreg[6],vreg[7], ctc_vector);
 for(int i=0;i<4;i++) printf(" [%d ie%d cnt%d run%d p%d tc%d pend%d ius%d]", i, ctc[i].ie, ctc[i].counter, ctc[i].running, ctc[i].period, ctc[i].tconst, ctc[i].pending, ctc[i].ius); printf("\n"); }
#endif
