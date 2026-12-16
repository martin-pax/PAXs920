// cr_psg.c — SN76489 (Melodik Ondry), podle SN76489.js z ondraspo186/sordm5:
// utlum 2 dB na krok (15 = ticho), 17bit LFSR TI (odbocky 2 a 3), kanaly nad Nyquistem se nemichaji.
#include <string.h>
#include <math.h>
#include "machine.h"

static int vol_tab(int gain, int n){
    static const int V[16] = { 10000, 7943, 6310, 5012, 3981, 3162, 2512, 1995, 1585, 1259, 1000, 794, 631, 501, 398, 0 };
    return gain * V[n & 15] / 10000;
}
void psg_init(Psg *p, uint32_t clock, int rate, int gain){
    memset(p, 0, sizeof(*p));
    p->clock = clock; p->rate = rate; p->gain = gain;
    psg_reset(p);
}
void psg_reset(Psg *p){
    memset(p->reg, 0, sizeof(p->reg));
    p->reg[1] = p->reg[3] = p->reg[5] = p->reg[7] = 15;
    p->latch = 0; p->phase[0] = p->phase[1] = p->phase[2] = 0; p->noise_phase = 0; p->lfsr = 0x10000;
}
void psg_write(Psg *p, int v){
    v &= 0xFF;
    int r;
    if (v & 0x80){
        r = p->latch = (v >> 4) & 7;
        if (r == 0 || r == 2 || r == 4) p->reg[r] = (p->reg[r] & 0x3F0) | (v & 15);
        else if (r == 6) p->reg[r] = v & 7;
        else p->reg[r] = v & 15;
    } else {
        r = p->latch;
        if (r == 0 || r == 2 || r == 4) p->reg[r] = (p->reg[r] & 15) | ((v & 0x3F) << 4);
        else if (r == 6) p->reg[r] = v & 7;
        else p->reg[r] = v & 15;
    }
    if (p->latch == 6){ p->lfsr = 0x10000; p->noise_phase = 0; }
}
static uint64_t step_for(Psg *p, uint32_t div){ return ((uint64_t)p->clock << 32) / ((uint64_t)div * p->rate); }
void psg_render_add(Psg *p, int *mix, int n){
    uint32_t st[3]; int amp[3];
    for (int c = 0; c < 3; c++){
        int per = p->reg[c * 2] & 0x3FF; if (!per) per = 0x400;
        uint32_t div = 32u * per;
        int ultra = (uint64_t)p->clock >= (uint64_t)div * p->rate / 2;
        st[c] = (uint32_t)step_for(p, div);
        amp[c] = ultra ? 0 : vol_tab(p->gain, p->reg[c * 2 + 1]);
    }
    int nr = p->reg[6] & 3;
    uint64_t nstep;
    if (nr == 3){ int per = p->reg[4] & 0x3FF; if (!per) per = 0x400; nstep = step_for(p, 32u * per); }
    else nstep = step_for(p, 512u << nr);
    int namp = vol_tab(p->gain, p->reg[7]), white = p->reg[6] & 4;
    if (!amp[0] && !amp[1] && !amp[2] && !namp){
        // ticho: jen posunout faze
        for (int c = 0; c < 3; c++) p->phase[c] += st[c] * (uint32_t)n;
        return;
    }
    for (int i = 0; i < n; i++){
        int m = 0;
        for (int c = 0; c < 3; c++){
            if (amp[c]) m += (p->phase[c] < 0x80000000u) ? amp[c] : -amp[c];
            p->phase[c] += st[c];
        }
        if (namp) m += (p->lfsr & 1) ? namp : -namp;
        p->noise_phase += nstep;
        int sh = (int)(p->noise_phase >> 32);
        p->noise_phase &= 0xFFFFFFFFu;
        while (sh-- > 0){
            int t1 = (p->lfsr >> 2) & 1, t2 = white ? (p->lfsr >> 3) & 1 : 0;
            p->lfsr >>= 1;
            if (t1 ^ t2) p->lfsr |= 0x10000;
        }
        mix[i] += m;
    }
}
