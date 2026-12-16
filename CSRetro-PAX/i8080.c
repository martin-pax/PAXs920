// i8080.c — jadro Intel 8080 (MHB8080A), prevod src/intel8080.js z emulatoru PMD 85 (MIT, viz licence/).
// Priznaky jako v originale (AC pres doplnkovy soucet, DAA, ANA quirk). Delky instrukci volitelne
// se zpomalenim videoprocesorem PMD 85 (model READY z webulatoru Mato): video_wait = 1.
#include <string.h>
#include "i8080.h"

static uint8_t PARITY[256];
static uint8_t CYC_PMD[256];
static int CYC_PMD_RET_TAKEN, CYC_PMD_CALL_TAKEN;
static const uint8_t CYC[256] = {
  4,10,7,5,5,5,7,4, 4,10,7,5,5,5,7,4,   4,10,7,5,5,5,7,4, 4,10,7,5,5,5,7,4,
  4,10,16,5,5,5,7,4, 4,10,16,5,5,5,7,4, 4,10,13,5,10,10,10,4, 4,10,13,5,5,5,7,4,
  5,5,5,5,5,5,7,5, 5,5,5,5,5,5,7,5,     5,5,5,5,5,5,7,5, 5,5,5,5,5,5,7,5,
  5,5,5,5,5,5,7,5, 5,5,5,5,5,5,7,5,     7,7,7,7,7,7,7,7, 5,5,5,5,5,5,7,5,
  4,4,4,4,4,4,7,4, 4,4,4,4,4,4,7,4,     4,4,4,4,4,4,7,4, 4,4,4,4,4,4,7,4,
  4,4,4,4,4,4,7,4, 4,4,4,4,4,4,7,4,     4,4,4,4,4,4,7,4, 4,4,4,4,4,4,7,4,
  5,10,10,10,11,11,7,11, 5,10,10,10,11,17,7,11, 5,10,10,10,11,11,7,11, 5,10,10,10,11,17,7,11,
  5,10,10,18,11,11,7,11, 5,5,10,5,11,17,7,11,   5,10,10,4,11,11,7,11, 5,5,10,4,11,17,7,11,
};

// strojove cykly instrukce: {delka, druh}; druh 0 = bez sbernice, 1 = cteni, 2 = zapis
typedef struct { uint8_t len, kind; } MC;
static int machine_cycles(int op, int taken, MC *m){
    enum { I = 0, R = 1, W = 2 };
    int lo = op & 7, hi = (op >> 3) & 7, n = 0;
#define C(l, k) (m[n].len = (l), m[n].kind = (k), n++)
    if (op == 0x76){ C(4,R); C(3,I); return n; }
    if (op >= 0x40 && op < 0x80){ if (lo == 6){ C(4,R); C(3,R); } else if (hi == 6){ C(4,R); C(3,W); } else C(5,R); return n; }
    if (op >= 0x80 && op < 0xC0){ C(4,R); if (lo == 6) C(3,R); return n; }
    if (op < 0x40){
        switch (lo){
            case 0: C(4,R); return n;
            case 1: if (op & 8){ C(4,R); C(3,I); C(3,I); } else { C(4,R); C(3,R); C(3,R); } return n;
            case 2:
                if (op == 0x02 || op == 0x12){ C(4,R); C(3,W); return n; }
                if (op == 0x0A || op == 0x1A){ C(4,R); C(3,R); return n; }
                if (op == 0x22){ C(4,R); C(3,R); C(3,R); C(3,W); C(3,W); return n; }
                if (op == 0x2A){ C(4,R); C(3,R); C(3,R); C(3,R); C(3,R); return n; }
                if (op == 0x32){ C(4,R); C(3,R); C(3,R); C(3,W); return n; }
                C(4,R); C(3,R); C(3,R); C(3,R); return n;
            case 3: C(5,R); return n;
            case 4: case 5: if (hi == 6){ C(4,R); C(3,R); C(3,W); } else C(5,R); return n;
            case 6: if (hi == 6){ C(4,R); C(3,R); C(3,W); } else { C(4,R); C(3,R); } return n;
            default: C(4,R); return n;
        }
    }
    switch (lo){
        case 0: C(5,R); if (taken){ C(3,R); C(3,R); } return n;
        case 1: if (op == 0xE9 || op == 0xF9) C(5,R); else { C(4,R); C(3,R); C(3,R); } return n;
        case 2: C(4,R); C(3,R); C(3,R); return n;
        case 3:
            if (op == 0xC3 || op == 0xCB){ C(4,R); C(3,R); C(3,R); return n; }
            if (op == 0xD3){ C(4,R); C(3,R); C(3,W); return n; }
            if (op == 0xDB){ C(4,R); C(3,R); C(3,R); return n; }
            if (op == 0xE3){ C(4,R); C(3,R); C(3,R); C(3,W); C(5,W); return n; }
            C(4,R); return n;
        case 4: C(5,R); C(3,R); C(3,R); if (taken){ C(3,W); C(3,W); } return n;
        case 5: if (op & 8){ C(5,R); C(3,R); C(3,R); C(3,W); C(3,W); } else { C(5,R); C(3,W); C(3,W); } return n;
        case 6: C(4,R); C(3,R); return n;
        default: C(5,R); C(3,W); C(3,W); return n;
    }
#undef C
}
static int video_cycles(const MC *m, int n){
    int t = 0;
    for (int i = 0; i < n; i++){
        if (m[i].kind && !(((t + 1) & 1) ^ (m[i].kind == 2 ? 1 : 0))) t++;
        t += m[i].len;
    }
    return t;
}
void i80_tables(void){
    static int done = 0;
    if (done) return;
    done = 1;
    for (int i = 0; i < 256; i++){ int p = 0, v = i; while (v){ p ^= v & 1; v >>= 1; } PARITY[i] = !p; }
    MC m[8];
    for (int op = 0; op < 256; op++) CYC_PMD[op] = video_cycles(m, machine_cycles(op, 0, m));
    CYC_PMD_RET_TAKEN = video_cycles(m, machine_cycles(0xC0, 1, m));
    CYC_PMD_CALL_TAKEN = video_cycles(m, machine_cycles(0xC4, 1, m));
}

void i80_reset(I8080 *c){
    int vw = c->video_wait; const I80Bus *bus = c->bus; int (*ia)(void) = c->intack;
    memset(c, 0, sizeof(*c));
    c->sp = 0xFFFF; c->pending_irq = -1; c->video_wait = vw; c->bus = bus; c->intack = ia;
    i80_tables();
}

#define RD(a)     c->bus->rd((a) & 0xFFFF)
#define WR(a, v)  c->bus->wr((a) & 0xFFFF, (v) & 0xFF)
#define HL ((c->h << 8) | c->l)
#define BC ((c->b << 8) | c->c)
#define DE ((c->d << 8) | c->e)
// pozor: argument se smi vyhodnotit jen jednou (fetch16/pop maji vedlejsi efekty)
static inline void set_hl(I8080 *c, int v){ c->h = (v >> 8) & 0xFF; c->l = v & 0xFF; }
static inline void set_bc(I8080 *c, int v){ c->b = (v >> 8) & 0xFF; c->c = v & 0xFF; }
static inline void set_de(I8080 *c, int v){ c->d = (v >> 8) & 0xFF; c->e = v & 0xFF; }
#define SET_HL(v) set_hl(c, (v))
#define SET_BC(v) set_bc(c, (v))
#define SET_DE(v) set_de(c, (v))

static inline int fetch(I8080 *c){ int v = RD(c->pc); c->pc = (c->pc + 1) & 0xFFFF; return v; }
static inline int fetch16(I8080 *c){ int lo = fetch(c); return lo | (fetch(c) << 8); }
static inline int rd16(I8080 *c, int a){ return RD(a) | (RD(a + 1) << 8); }
static inline void wr16(I8080 *c, int a, int v){ WR(a, v); WR(a + 1, v >> 8); }
static inline void push(I8080 *c, int v){ c->sp = (c->sp - 2) & 0xFFFF; wr16(c, c->sp, v); }
static inline int pop(I8080 *c){ int v = rd16(c, c->sp); c->sp = (c->sp + 2) & 0xFFFF; return v; }
static inline void zsp(I8080 *c, int v){ c->fz = v == 0; c->fs = (v & 0x80) != 0; c->fp = PARITY[v]; }
static inline int getf(I8080 *c){ return (c->fs ? 0x80 : 0) | (c->fz ? 0x40 : 0) | (c->fac ? 0x10 : 0) | (c->fp ? 4 : 0) | 2 | (c->fcy ? 1 : 0); }
static inline void setf(I8080 *c, int v){ c->fs = (v & 0x80) != 0; c->fz = (v & 0x40) != 0; c->fac = (v & 0x10) != 0; c->fp = (v & 4) != 0; c->fcy = v & 1; }

static inline void add8(I8080 *c, int x, int cy){
    int a = c->a, r = a + x + cy;
    c->fac = ((a & 15) + (x & 15) + cy) > 15; c->fcy = r > 255;
    c->a = r & 255; zsp(c, c->a);
}
static inline void sub8(I8080 *c, int x, int borrow){
    int a = c->a, cy = borrow ? 0 : 1, nb = ~x & 255, r = a + nb + cy;
    c->fac = ((a & 15) + (nb & 15) + cy) > 15; c->fcy = !(r > 255);
    c->a = r & 255; zsp(c, c->a);
}
static inline void cmp8(I8080 *c, int x){
    int a = c->a, nb = ~x & 255, r = a + nb + 1;
    c->fac = ((a & 15) + (nb & 15) + 1) > 15; c->fcy = !(r > 255);
    zsp(c, r & 255);
}
static inline void ana8(I8080 *c, int x){ int r = c->a & x; c->fac = ((c->a | x) & 8) != 0; c->fcy = 0; zsp(c, r); c->a = r; }
static inline void xra8(I8080 *c, int x){ int r = c->a ^ x; c->fac = 0; c->fcy = 0; zsp(c, r); c->a = r; }
static inline void ora8(I8080 *c, int x){ int r = c->a | x; c->fac = 0; c->fcy = 0; zsp(c, r); c->a = r; }
static inline int inr8(I8080 *c, int v){ int r = (v + 1) & 255; c->fac = (v & 15) == 15; zsp(c, r); return r; }
static inline int dcr8(I8080 *c, int v){ int r = (v - 1) & 255; c->fac = (v & 15) != 0; zsp(c, r); return r; }
static inline void dad(I8080 *c, int rp){ int r = HL + rp; c->fcy = r > 0xFFFF; SET_HL(r & 0xFFFF); }
static void daa(I8080 *c){
    int a = c->a, add = 0, cy = c->fcy;
    if (c->fac || (a & 15) > 9) add |= 6;
    if (c->fcy || (a >> 4) > 9 || ((a >> 4) == 9 && (a & 15) > 9)){ add |= 0x60; cy = 1; }
    c->fac = ((a & 15) + (add & 15)) > 15;
    a = (a + add) & 255; zsp(c, a); c->fcy = cy; c->a = a;
}
static inline int getr(I8080 *c, int i){
    switch (i){ case 0: return c->b; case 1: return c->c; case 2: return c->d; case 3: return c->e;
                case 4: return c->h; case 5: return c->l; case 6: return RD(HL); default: return c->a; }
}
static inline void setr(I8080 *c, int i, int v){
    v &= 255;
    switch (i){ case 0: c->b = v; break; case 1: c->c = v; break; case 2: c->d = v; break; case 3: c->e = v; break;
                case 4: c->h = v; break; case 5: c->l = v; break; case 6: WR(HL, v); break; default: c->a = v; }
}
static inline int cond(I8080 *c, int cc){
    switch (cc){ case 0: return !c->fz; case 1: return c->fz; case 2: return !c->fcy; case 3: return c->fcy;
                 case 4: return !c->fp; case 5: return c->fp; case 6: return !c->fs; default: return c->fs; }
}

int i80_step(I8080 *c){
    if (c->inte && c->intack){                 // 8259: CALL vektor ve trech cyklech INTA
        int v = c->intack();
        if (v >= 0){ c->inte = 0; c->halted = 0; push(c, c->pc); c->pc = v & 0xFFFF; c->cycles += 17; return 17; }
    }
    if (c->inte && c->pending_irq >= 0){
        c->inte = 0; c->halted = 0;
        int v = c->pending_irq; c->pending_irq = -1;
        push(c, c->pc); c->pc = v * 8;
        c->cycles += 11; return 11;
    }
    if (c->halted){ c->cycles += 4; return 4; }
    int odd = c->cycles & 1;
    int op = fetch(c), extra = 0;
    if (op >= 0x40 && op < 0x80 && op != 0x76) setr(c, (op >> 3) & 7, getr(c, op & 7));
    else if (op >= 0x80 && op < 0xC0){
        int v = getr(c, op & 7);
        switch ((op >> 3) & 7){
            case 0: add8(c, v, 0); break; case 1: add8(c, v, c->fcy); break;
            case 2: sub8(c, v, 0); break; case 3: sub8(c, v, c->fcy); break;
            case 4: ana8(c, v); break; case 5: xra8(c, v); break;
            case 6: ora8(c, v); break; default: cmp8(c, v); break;
        }
    } else switch (op){
        case 0x00: case 0x08: case 0x10: case 0x18: case 0x20: case 0x28: case 0x30: case 0x38: break;
        case 0x01: SET_BC(fetch16(c)); break;
        case 0x11: SET_DE(fetch16(c)); break;
        case 0x21: SET_HL(fetch16(c)); break;
        case 0x31: c->sp = fetch16(c); break;
        case 0x02: WR(BC, c->a); break;
        case 0x12: WR(DE, c->a); break;
        case 0x0A: c->a = RD(BC); break;
        case 0x1A: c->a = RD(DE); break;
        case 0x22: wr16(c, fetch16(c), HL); break;
        case 0x2A: SET_HL(rd16(c, fetch16(c))); break;
        case 0x32: WR(fetch16(c), c->a); break;
        case 0x3A: c->a = RD(fetch16(c)); break;
        case 0x06: c->b = fetch(c); break;
        case 0x0E: c->c = fetch(c); break;
        case 0x16: c->d = fetch(c); break;
        case 0x1E: c->e = fetch(c); break;
        case 0x26: c->h = fetch(c); break;
        case 0x2E: c->l = fetch(c); break;
        case 0x36: { int v = fetch(c); WR(HL, v); break; }
        case 0x3E: c->a = fetch(c); break;
        case 0x03: SET_BC((BC + 1) & 0xFFFF); break;
        case 0x13: SET_DE((DE + 1) & 0xFFFF); break;
        case 0x23: SET_HL((HL + 1) & 0xFFFF); break;
        case 0x33: c->sp = (c->sp + 1) & 0xFFFF; break;
        case 0x0B: SET_BC((BC - 1) & 0xFFFF); break;
        case 0x1B: SET_DE((DE - 1) & 0xFFFF); break;
        case 0x2B: SET_HL((HL - 1) & 0xFFFF); break;
        case 0x3B: c->sp = (c->sp - 1) & 0xFFFF; break;
        case 0x04: c->b = inr8(c, c->b); break;
        case 0x0C: c->c = inr8(c, c->c); break;
        case 0x14: c->d = inr8(c, c->d); break;
        case 0x1C: c->e = inr8(c, c->e); break;
        case 0x24: c->h = inr8(c, c->h); break;
        case 0x2C: c->l = inr8(c, c->l); break;
        case 0x34: WR(HL, inr8(c, RD(HL))); break;
        case 0x3C: c->a = inr8(c, c->a); break;
        case 0x05: c->b = dcr8(c, c->b); break;
        case 0x0D: c->c = dcr8(c, c->c); break;
        case 0x15: c->d = dcr8(c, c->d); break;
        case 0x1D: c->e = dcr8(c, c->e); break;
        case 0x25: c->h = dcr8(c, c->h); break;
        case 0x2D: c->l = dcr8(c, c->l); break;
        case 0x35: WR(HL, dcr8(c, RD(HL))); break;
        case 0x3D: c->a = dcr8(c, c->a); break;
        case 0x09: dad(c, BC); break;
        case 0x19: dad(c, DE); break;
        case 0x29: dad(c, HL); break;
        case 0x39: dad(c, c->sp); break;
        case 0x07: { int cy = c->a >> 7; c->a = ((c->a << 1) | cy) & 255; c->fcy = cy; break; }
        case 0x0F: { int cy = c->a & 1; c->a = ((c->a >> 1) | (cy << 7)) & 255; c->fcy = cy; break; }
        case 0x17: { int cy = c->a >> 7; c->a = ((c->a << 1) | c->fcy) & 255; c->fcy = cy; break; }
        case 0x1F: { int cy = c->a & 1; c->a = ((c->a >> 1) | (c->fcy << 7)) & 255; c->fcy = cy; break; }
        case 0x27: daa(c); break;
        case 0x2F: c->a = ~c->a & 255; break;
        case 0x37: c->fcy = 1; break;
        case 0x3F: c->fcy = !c->fcy; break;
        case 0x76: c->halted = 1; break;
        case 0xC6: add8(c, fetch(c), 0); break;
        case 0xCE: add8(c, fetch(c), c->fcy); break;
        case 0xD6: sub8(c, fetch(c), 0); break;
        case 0xDE: sub8(c, fetch(c), c->fcy); break;
        case 0xE6: ana8(c, fetch(c)); break;
        case 0xEE: xra8(c, fetch(c)); break;
        case 0xF6: ora8(c, fetch(c)); break;
        case 0xFE: cmp8(c, fetch(c)); break;
        case 0xC0: case 0xC8: case 0xD0: case 0xD8: case 0xE0: case 0xE8: case 0xF0: case 0xF8:
            if (cond(c, (op >> 3) & 7)){ c->pc = pop(c); extra = 6; } break;
        case 0xC9: case 0xD9: c->pc = pop(c); break;
        case 0xC3: case 0xCB: c->pc = fetch16(c); break;
        case 0xC2: case 0xCA: case 0xD2: case 0xDA: case 0xE2: case 0xEA: case 0xF2: case 0xFA:
            { int a = fetch16(c); if (cond(c, (op >> 3) & 7)) c->pc = a; break; }
        case 0xCD: case 0xDD: case 0xED: case 0xFD: { int a = fetch16(c); push(c, c->pc); c->pc = a; break; }
        case 0xC4: case 0xCC: case 0xD4: case 0xDC: case 0xE4: case 0xEC: case 0xF4: case 0xFC:
            { int a = fetch16(c); if (cond(c, (op >> 3) & 7)){ push(c, c->pc); c->pc = a; extra = 6; } break; }
        case 0xC7: case 0xCF: case 0xD7: case 0xDF: case 0xE7: case 0xEF: case 0xF7: case 0xFF:
            push(c, c->pc); c->pc = op & 0x38; break;
        case 0xC1: SET_BC(pop(c)); break;
        case 0xD1: SET_DE(pop(c)); break;
        case 0xE1: SET_HL(pop(c)); break;
        case 0xF1: { int v = pop(c); c->a = (v >> 8) & 255; setf(c, v & 255); break; }
        case 0xC5: push(c, BC); break;
        case 0xD5: push(c, DE); break;
        case 0xE5: push(c, HL); break;
        case 0xF5: push(c, (c->a << 8) | getf(c)); break;
        case 0xE3: { int t = rd16(c, c->sp); wr16(c, c->sp, HL); SET_HL(t); break; }
        case 0xE9: c->pc = HL; break;
        case 0xEB: { int t = HL; SET_HL(DE); SET_DE(t); break; }
        case 0xF9: c->sp = HL; break;
        case 0xF3: c->inte = 0; break;
        case 0xFB: c->inte = 1; break;
        case 0xD3: { int p = fetch(c); c->bus->out(p, c->a); break; }
        case 0xDB: { int p = fetch(c); c->a = c->bus->in(p) & 255; break; }
    }
    int t;
    if (c->video_wait){
        if (extra) t = ((op & 0xC7) == 0xC0) ? CYC_PMD_RET_TAKEN : CYC_PMD_CALL_TAKEN;
        else t = CYC_PMD[op];
        t += odd;
    } else t = CYC[op] + extra;
    c->cycles += t;
    return t;
}
