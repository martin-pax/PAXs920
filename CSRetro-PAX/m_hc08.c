// m_hc08.c — TNS HC-08 (JZD Slusovice 1988) pro CS retro 8bit. Jiny pocitac nez TNS GC (m_tns.c)!
// Z80 3,072 MHz (12,288/4), RAM 64K + 256K (5 bank po 64K), boot ROM zavadec FWLP v1.2 (FL1 na 0000, FL2 na 1000,
// vypina se OUT 1C), radic disket WD2797 (porty 18-1B, data pres NMI pri DRQ, vyber mechaniky port 14),
// 5,25" DD 40 stop x 2 strany x 9 sektoru x 512 B (.img 368640 B), klavesnice matice 16x8 (IN 11h, sloupec v B,
// aktivni 0), PPI1 (10-13: port C = video rezim/zvuk), PPIMAP (28-2B: banky AZ/AC, MAPON), PFD (kopirovani mezi
// strankami: kazdy datovy cyklus bez M1 strida zdrojovou a cilovou stranku, zapnuti/vypnuti se zpozdenim 2 M1),
// DEFMAP/MAPF (20-27: mapovaci tabulky 16x4 bity 7489), text 64x21 znaku 8x12 (atribut + znak od F580).
// Vychazi z poznamek a disasembleru zavadece (tnsrom.asm, tnsmem.txt) z MAME skeleton tnshc08 (Ikon); schema sapi.cz.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/input.h>
#include "machine.h"
#include "z80emu.h"
#include "z80user.h"

#define CPU_HZ 3072000
#define T_FRAME (CPU_HZ / 50)
#ifdef CR_PC
#define W 512                                   // PC build: native 512 dots per line (no reduction to 320)
#else
#define W 320
#endif
#define H 256
#define RAMSZ 0x50000
#define BPS 512
#define SPT 9
#define SIDES 2
#define TRKS 40
#define DSIZE (BPS * SPT * SIDES * TRKS)

extern const unsigned char hc08_rom[4096], hc08_chargen[4096];
int cr_inflate(const unsigned char *src, unsigned srclen, unsigned char *dst, unsigned dstlen);

static Z80_STATE cpu;
static uint8_t *ram;
static long long tick;
static int halted;
static uint16_t vbuf[W * H];
static char g_status[64];
#ifdef HC_DEBUG
static void hc_snap(const char *why);
#define DBGSNAP(w) hc_snap(w)
#define DBG(...) fprintf(stderr, __VA_ARGS__)
#else
#define DBG(...) do {} while (0)
#define DBGSNAP(w) do {} while (0)
#endif

// ---------------- pamet a mapovani ----------------
static int rom_on, rom_off;              // zavadec v 0000-1FFF (do OUT 1C; vypne se az po dalsi instrukci JP (HL))
static int ppa = 0xFF, ppb, ppc;         // PPIMAP IC90: PA = AZ16-18 (0-2), AC16-19 (3-6); PC7 = MAPON
static int p1c;                          // PPI1 IC89 port C: PC0 zvuk, PC1 MOD2, PC2 GRAF/ZN, PC3-6 /AG15-18
static int p1ctl, pmctl;
static uint8_t defmap[16], mapf[16];
// PFD a MAP jako na TNS GC (m_tns.c): posuvny registr zpozdeni 3 cyklu sbernice (M1, cteni, zapis, I/O),
// preklapec pflp se preklapi kazdym cyklem; OUT 28h ho nuluje. Aktivni PFD: datovy cyklus pflp=1 -> AZ (PA0-2),
// pflp=0 -> AC (PA4-7). Overeno na vsech typech pouziti v OS (LDIR, NOP NOP LD, LD A,n / LD (HL),A, konzole).
static int pfle[4], pflp, mape[5];
#define pfd_on pfle[3]
static long nm1;                         // pocet M1 (ladeni)

#define mapon mape[4]                     // MAPON: prepina OUT (24h) (mape[0]), plati po 4 cyklech (OUT 24h / EI / RETI: az pro POP); stav IN (2Ah) bit 7
// fyzicka adresa pro CPU: s MAPON pres DEFMAP (index = blok 8K A15-A13 *2 + sada PPIMAP PC0, data D6-D1 = A18-A13)
static inline int map_addr(int a){
    if (!mapon) return a;
    int e = defmap[((a >> 13) << 1) | (ppc & 1)];
    return ((e >> 1) & 0x3F) << 13 | (a & 0x1FFF);
}
static inline int cpu_base(void){ return 0; }
static inline int rom_rd(int a){
    if (a < 0x0800) return hc08_rom[a];
    if (a >= 0x1000 && a < 0x1800) return hc08_rom[0x800 + (a - 0x1000)];
    return 0xFF;
}
static inline int prd(int p){ return p < RAMSZ ? ram[p] : 0xFF; }
static inline void pwr(int p, int v){
#ifdef HC_DEBUG
    { extern long hc_bw[16]; static int nb[16]; int b = p >> 16; if (b < 16) hc_bw[b]++; if (b == 1 && p >= 0x10100 && nb[b]++ < 20 && getenv("HC_BANKW")){ extern int hc_ring[64], hc_rp; fprintf(stderr, "[BANKW] %05X <- %02X map %d set %d pfd %d po %04X>%04X\n", p, v, mapon, ppc & 1, pfd_on, hc_ring[(hc_rp - 1) & 63] >> 16, hc_ring[(hc_rp - 1) & 63] & 0xFFFF); } }
    { static int n, on = -1; extern int hc_frame_no; if (on < 0) on = getenv("HC_B4W") ? atoi(getenv("HC_B4W")) : 0;
      if (on && hc_frame_no >= on && p >= 0x40000 && p < 0x50000 && (p & 0x7FFF) < 0x7580 && n < 40){ n++; extern int hc_ring[64], hc_rp; fprintf(stderr, "[B4W] %05X <- %02X map %d set %d po %04X>%04X\n", p, v, mapon, ppc & 1, hc_ring[(hc_rp - 1) & 63] >> 16 & 0xFFFF, hc_ring[(hc_rp - 1) & 63] & 0xFFFF); } }
#endif
    if (p < RAMSZ) ram[p] = v; }
static inline void bus_cycle(void){
    mape[4] = mape[3]; mape[3] = mape[2]; mape[2] = mape[1]; mape[1] = mape[0];
    pfle[3] = pfle[2]; pfle[2] = pfle[1]; pfle[1] = pfle[0];
    pflp ^= 1;
}
static inline void m1_tick(void){
    nm1++;
    if (rom_off && --rom_off == 0) rom_on = 0;

}
// PFD okno na HC-08 (OUT 28h = PA, zavira IN/OUT 2Ch): datove cykly v celem 64K (LDIR s PA 03h cte F980h z banky 3),
// instrukce jen v 0000-7FFF z AZ (HCVTEST na skutecnem stroji); zapnuti po 2 M1, vypnuti po 1 M1.
// Preklapec se nuluje pri zapnuti a preklapi kazdym cyklem pameti (M1 i data); datovy cyklus pri 0 jde do AZ = PA0-2,
// pri 1 do AC = PA4-7. Overeno na vsech pouzitich v OS: LDIR hned po OUT cte z AZ a zapisuje do AC (PA 30h uklada
// do banky 3, PA 03h z ni nacita), "NOP NOP LD (HL),r" i "NOP NOP LD r,(HL)" trefi AC, a konzole zapisuje atribut
// a znak "LD (HL),C / INC HL / NOP / LD (HL),B" — NOP srovna paritu, oba zapisy jdou do AC.
static int rd_addr(int a){
    if (pfd_on) return ((pflp ? (ppa & 7) : (ppa >> 4) & 15) << 16) | a;   // data: cele 64K
    return map_addr(a);
}
static int wr_addr(int a){ return rd_addr(a); }
static int code_addr(int a){
    if (pfd_on && a < 0x8000) return ((ppa & 7) << 16) | a;
    return map_addr(a);
}
static int hc_rdop(int a){                // operand instrukce: jako M1
    tick += 3;
    int v = (rom_on && a < 0x2000) ? rom_rd(a) : prd(code_addr(a));
    bus_cycle();
    return v;
}
#ifdef HC_DEBUG
static void hc_snap(const char *why);
#endif
static int hc_fetch(int a){
    tick += 4;
    m1_tick();
#ifdef HC_DEBUG
    { static unsigned char *seen; static int on = -1; extern int hc_frame_no;
      if (on < 0){ on = getenv("HC_PCSET") ? atoi(getenv("HC_PCSET")) : 0; if (on) seen = calloc(65536, 1); }
      if (on && hc_frame_no >= on && mapon) seen[a] = 1;
      if (on && hc_frame_no == on + 2000 && seen){ FILE *f = fopen(getenv("HC_PCOUT"), "wb"); if (f){ fwrite(seen, 1, 65536, f); fclose(f); } free(seen); seen = NULL; on = 0; } }
    { static int tr = -1, prev; if (tr < 0) tr = getenv("HC_OSCALL") ? 1 : 0;
      if (tr && mapon && a >= 0xE000 && prev < 0xE000 && prev >= 0x100) fprintf(stderr, "[OSCALL] %04X z %04X C=%02X\n", a, prev, cpu.registers.byte[Z80_C]);
      prev = a; }
    { static int bl = -1; if (bl < 0) bl = getenv("HC_BDOS") ? 1 : 0;
      if (bl && a == 0x0005 && !rom_on && mapon){ int de = cpu.registers.word[Z80_DE]; fprintf(stderr, "[BDOS] C=%02X B=%02X DE=%04X:", cpu.registers.byte[Z80_C], cpu.registers.byte[Z80_B], de);
        for (int i = 0; i < 12; i++) fprintf(stderr, " %02X", prd(map_addr((de + i) & 0xFFFF))); fprintf(stderr, "\n"); } }
    { extern int hc_ring[64], hc_rp; static int la; if ((unsigned)(a - la) > 4) hc_ring[hc_rp++ & 63] = (la << 16) | a; la = a;
      static int brk = -2, done; if (brk == -2){ const char *t = getenv("HC_BRK"); brk = t ? (int)strtol(t, 0, 16) : -1; }
      if (a == brk && !rom_on && !done){ done = 1; hc_snap("BRK"); }
      static int doneff; if (!rom_on && !doneff && getenv("HC_BRKFF") && prd(code_addr(a)) == 0xFF){ doneff = 1; fprintf(stderr, "[FF at %04X]\n", a); hc_snap("FF"); } }
    { static long n; static int last = -1; if (!rom_on && n < 400 && getenv("HC_TRACE")){ if (a != last + 1 && a != last + 2 && a != last + 3 && a != last + 4) { fprintf(stderr, "%04X ", a); n++; } } last = a; }
#endif
    int v = (rom_on && a < 0x2000) ? rom_rd(a) : prd(code_addr(a));
    bus_cycle();
    return v;
}
static int hc_rd(int a){
    tick += 3;
    int v = (rom_on && a < 0x2000) ? rom_rd(a) : prd(rd_addr(a));
    bus_cycle();
    return v;
}
static void hc_wr(int a, int v){
    tick += 3;
#ifdef HC_DEBUG
    { static int n, on = -1; extern int hc_frame_no; if (on < 0) on = getenv("HC_PFDW") ? atoi(getenv("HC_PFDW")) : 0;
      if (on && hc_frame_no >= on && pfd_on && n < 60 && (a < 0x7580 || a >= 0x8000)){ n++; fprintf(stderr, "[PFDW] a %04X -> %05X v %02X PA %02X pflp %d\n", a, wr_addr(a), v, ppa, pflp); } }
#endif
#ifdef HC_DEBUG
    { static int w = -2; if (w == -2){ const char *t = getenv("HC_WATCH"); w = t ? (int)strtol(t, 0, 16) : -1; }
      if (a == w){ extern int hc_ring[64], hc_rp; fprintf(stderr, "[WATCH] %04X <- %02X (pfd %d) po skoku %04X>%04X\n", a, v, pfd_on, hc_ring[(hc_rp - 1) & 63] >> 16, hc_ring[(hc_rp - 1) & 63] & 0xFFFF); } }
#endif
    pwr(wr_addr(a), v);
    bus_cycle();
}

// ---------------- radic disket WD2797 ----------------
typedef struct { uint8_t *img; char path[300]; int dirty; } Drive;
static Drive drv[2];
static int fd_sel = -1;                  // vybrana mechanika
static int wd_st, wd_trk, wd_sec, wd_dat, wd_cmd, wd_side, wd_busy_t, wd_drq, wd_pos, wd_len, wd_type, wd_nmi_done;
static long long wd_next;                     // tick, kdy je dalsi bajt (DRQ)
static uint8_t wd_buf[BPS];
static long wd_off;                      // pozice sektoru v obrazu
static int wd_writing;

static int wd_ready(void){ return fd_sel >= 0 && drv[fd_sel].img; }
static int wd_find(void){
    if (wd_trk >= TRKS || wd_sec < 1 || wd_sec > SPT) return 0;
    wd_off = ((long)(wd_trk * SIDES + wd_side) * SPT + (wd_sec - 1)) * BPS;
    return 1;
}
static void ctc_clock(int c, int n);
static void wd_done(int st){ wd_st = st; wd_drq = 0; wd_len = 0; wd_busy_t = 0; ctc_clock(0, 0); }   // INTRQ -> CLK/TRG0 CTC0
static void wd_command(int v){
    DBG("[WD] cmd %02X trk %d sec %d side %d dat %d sel %d pc %04X\n", v, wd_trk, wd_sec, (v >> 1) & 1, wd_dat, fd_sel, cpu.pc);
    if ((v & 0xF0) == 0xD0){ wd_done(wd_ready() ? (wd_trk == 0 ? 0x24 : 0x20) : 0x80); wd_type = 4; return; }
    if (wd_st & 1) return;               // busy: ignorovat (krome Force Interrupt)
    wd_cmd = v; wd_drq = 0; wd_len = 0; wd_pos = 0; wd_writing = 0;
    if (!(v & 0x80)){                    // typ I: restore / seek / step
        wd_type = 1;
        int c = v >> 4;
        if (c == 0) wd_trk = 0;
        else if (c == 1) wd_trk = wd_dat;
        else if (c >= 4 && c <= 5){ if (wd_trk < TRKS - 1) wd_trk++; }
        else if (c >= 6){ if (wd_trk > 0) wd_trk--; }
        if (wd_trk < 0) wd_trk = 0;
        wd_st = 1; wd_busy_t = 3000;     // ~1 ms
        return;
    }
    wd_type = 2;
    if (!wd_ready()){ wd_done(0x80); return; }
    wd_side = (v >> 1) & 1;
    int c = v & 0xF0;
    if (c == 0x80 || c == 0x90){         // READ SECTOR
        if (!wd_find()){ wd_done(0x10); return; }
        memcpy(wd_buf, drv[fd_sel].img + wd_off, BPS);
        wd_len = BPS; wd_st = 1; wd_next = tick + 400; wd_nmi_done = 0;
    } else if (c == 0xA0 || c == 0xB0){  // WRITE SECTOR
        if (!wd_find()){ wd_done(0x10); return; }
        wd_len = BPS; wd_writing = 1; wd_st = 1; wd_next = tick + 400; wd_nmi_done = 0;
    } else if (c == 0xC0){               // READ ADDRESS
        wd_buf[0] = wd_trk; wd_buf[1] = wd_side; wd_buf[2] = wd_sec < 1 || wd_sec > SPT ? 1 : wd_sec; wd_buf[3] = 2; wd_buf[4] = 0; wd_buf[5] = 0;
        wd_len = 6; wd_st = 1; wd_next = tick + 400; wd_nmi_done = 0;
    } else wd_done(0x10);                // read/write track: nepodporovano
}
static void wd_tick(void){
    if (wd_busy_t > 0){
        wd_busy_t -= 64;
        if (wd_busy_t <= 0) wd_done((wd_ready() ? 0x20 : 0x80) | (wd_trk == 0 ? 0x04 : 0));
        return;
    }
    if (wd_len && !wd_drq && tick >= wd_next){ wd_drq = 1; wd_nmi_done = 0; }
}
static int wd_status(void){
    int s = wd_st;
    if (wd_type == 2 || wd_type == 4){ s = (s & ~0x02) | (wd_drq ? 0x02 : 0); }
    if (!wd_ready()) s |= 0x80;
    return s;
}
static void wd_byte_done(void){
    wd_drq = 0; wd_pos++;
    if (wd_pos >= wd_len){
        if (wd_writing){ memcpy(drv[fd_sel].img + wd_off, wd_buf, BPS); drv[fd_sel].dirty = 1; }
        if ((wd_cmd & 0xF0) == 0xC0) wd_sec = wd_buf[0];   // READ ADDRESS: cislo stopy do sektorového registru
        wd_done(0);
        if ((wd_cmd & 0x10) && (wd_cmd & 0xE0) != 0xC0){   // vice sektoru
            wd_sec++;
            if (wd_find()){ if (!wd_writing) memcpy(wd_buf, drv[fd_sel].img + wd_off, BPS); wd_len = BPS; wd_pos = 0; wd_st = 1; wd_next = tick + 400; }
        }
    } else wd_next = tick + 60;
}
static int wd_read_data(void){
    if (wd_drq && !wd_writing){ wd_dat = wd_buf[wd_pos]; wd_byte_done(); }
    return wd_dat;
}
static void wd_write_data(int v){
    wd_dat = v;
    if (wd_drq && wd_writing){ wd_buf[wd_pos] = v; wd_byte_done(); }
}
static void wd_flush(int d){
    if (d >= 0 && drv[d].path[0] && drv[d].dirty){
        FILE *f = fopen(drv[d].path, "r+b");
        if (f){ fwrite(drv[d].img, 1, DSIZE, f); fclose(f); }
        drv[d].dirty = 0;
    }
}
static void fd_select(int v){
    int s = (v & 2) ? 0 : (v & 4) ? 1 : -1;
    if (s != fd_sel){ wd_flush(fd_sel); fd_sel = s; }
}

// ---------------- klavesnice: matice 16 sloupcu (B) x 8 radku (bit 7..0), aktivni 0 ----------------
// rozlozeni podle tabulky zavadece table_key_ascii (index = sloupec*8 + poradi bitu od bitu 7)
static uint8_t kmat[16];                 // stisknute bity (1 = stisk)
static int key_index_of(int ascii){
    const uint8_t *t = hc08_rom + 0x51E;  // table_key_ascii (v1.2) — dohledano v hc_start
    for (int i = 0; i < 128; i++) if (t[i] == ascii) return i;
    return -1;
}
static int ktab = -1;                    // offset tabulky v ROM


// ---------------- Z80 CTC x2 (IC87 = CTC0 porty 00-03, IC88 = CTC1 porty 04-07), preruseni IM2 ----------------
typedef struct { int ctl, tc, cnt, acc, run, wtc, pend; } CtcCh;
static CtcCh ctc[2][4];
static int ctc_vec[2];
static void ctc_zc(int c, int n){
    CtcCh *h = &ctc[c][n];
    if (h->ctl & 0x80) h->pend = 1;
}
static void ctc_write(int c, int n, int v){
    CtcCh *h = &ctc[c][n];
    if (h->wtc){ h->tc = v ? v : 256; h->cnt = h->tc; h->acc = 0; h->wtc = 0; h->run = 1; return; }
    if (v & 1){
        h->ctl = v;
        if (v & 2){ h->run = 0; h->pend = 0; }
        if (v & 4) h->wtc = 1;
        if (!(v & 0x80)) h->pend = 0;
        DBG("[CTC%d.%d] ctl %02X\n", c, n, v);
    } else if (n == 0) ctc_vec[c] = v & 0xF8;
}
static int ctc_read(int c, int n){ return ctc[c][n].cnt & 0xFF; }
static void ctc_tick(int t){                 // casovace (rezim timer): takt CPU / predelicka 16 nebo 256
    for (int c = 0; c < 2; c++) for (int n = 0; n < 4; n++){
        CtcCh *h = &ctc[c][n];
        if (!h->run || (h->ctl & 0x40)) continue;
        int pre = (h->ctl & 0x20) ? 256 : 16;
        h->acc += t;
        while (h->acc >= pre){ h->acc -= pre; if (--h->cnt <= 0){ h->cnt = h->tc; ctc_zc(c, n); } }
    }
}
static void ctc_clock(int c, int n){          // vnejsi takt pro rezim citac
    CtcCh *h = &ctc[c][n];
    if (!h->run || !(h->ctl & 0x40)) return;
    if (--h->cnt <= 0){ h->cnt = h->tc; ctc_zc(c, n); }
}
static int ctc_irq(void){                     // nejvyssi priorita: CTC1, pak CTC0 (retez IC88, IC87, SIO, PIO)
    static const int order[2] = { 1, 0 };
    for (int k = 0; k < 2; k++){ int c = order[k]; for (int n = 0; n < 4; n++) if (ctc[c][n].pend){ ctc[c][n].pend = 0; return ctc_vec[c] | (n << 1); } }
    return -1;
}
static int ctc_pending(void){ for (int c = 0; c < 2; c++) for (int n = 0; n < 4; n++) if (ctc[c][n].pend) return 1; return 0; }

// ---------------- I/O ----------------
static int hc_in_(int port);
static int hc_in(int port){
    int v = hc_in_(port); bus_cycle();
#ifdef HC_DEBUG
    { extern long hc_inc[256]; hc_inc[port & 0xFF]++; }
#endif
    return v; }
static int hc_in_(int port){
    tick += 4;
    int lo = port & 0xFF, hi = (port >> 8) & 0xFF;
    switch (lo){
        case 0x10: return 0xFF;                                   // mys
        case 0x11: { int c = hi & 15; return (~kmat[c]) & 0xFF; } // klavesnice
        case 0x12: return p1c;
        case 0x18: return wd_status();
        case 0x19: return wd_trk;
        case 0x1A: return wd_sec;
        case 0x1B: return wd_read_data();
        case 0x28: return ppa;
        case 0x29: return (~defmap[hi >> 4]) & 0xFF;            // zpetne cteni mapovaci RAM (invertovane, B = index)
        case 0x2A: return (ppc & 0x7F) | (mape[0] ? 0x80 : 0);
        case 0x2C: case 0x2D: case 0x2E: case 0x2F: memset(pfle, 0, sizeof(pfle)); return 0xFF;
    }
    if (lo < 0x08) return ctc_read(lo >> 2, lo & 3);
    if (lo == 0x0E || lo == 0x0F) return 0x04;     // SIO RR0: nic neprislo (bit0 = 0), vysilac volny (bit2); sit TNS-NET nepripojena
    if (lo == 0x0C || lo == 0x0D) return 0x00;
    if (lo < 0x10){ DBG("[CIO] in %02X\n", lo); return 0xFF; }          // CTC / PIO / SIO (zatim)
    DBG("[IO] in %04X pc %04X\n", port, cpu.pc);
    return 0xFF;
}
// ---------------- zvuk: tonovy generator ZIO (citac 74LS193 plneny z A8-A15 pri OUT na port 12h, za nim deleni 2) ----
// f = TONE_CLK / (2 * (256 - delic)), zapina bit 0 portu 12h. Takt generatoru neni zmereny: 125 kHz odhadnuto tak,
// aby melodie Manic Miner HC (B = 256 - hodnota ze ZX) sedela na puvodni vysky; pipnuti klavesnice (BBh) ~ 900 Hz.
#define TONE_CLK 125000
#define MAXEV 512
static long long snd_t0;                      // tick na zacatku snimku
static int  ev_n, ev_t[MAXEV], ev_v[MAXEV];   // zmeny (tick od zacatku snimku, (zap << 8) | delic)
static int  tone_div = 0xBB, tone_on;
static void tone_event(void){
    if (ev_n < MAXEV){ ev_t[ev_n] = (int)(tick - snd_t0); ev_v[ev_n] = (tone_on << 8) | tone_div; ev_n++; }
}
static void ppi_bsr(int *pc, int v){ int b = (v >> 1) & 7; if (v & 1) *pc |= 1 << b; else *pc &= ~(1 << b); }
static void hc_out_(int port, int v);
static void hc_out(int port, int v, int elapsed){ (void)elapsed; hc_out_(port, v); bus_cycle(); }
static void hc_out_(int port, int v){
    tick += 4;
    int lo = port & 0xFF, hi = (port >> 8) & 0xFF;
    v &= 0xFF;
    switch (lo){
        case 0x10: case 0x11: return;
        case 0x12: p1c = v; tone_div = hi; tone_on = v & 1; tone_event(); return;   // A8-A15 = delic tonu
        case 0x13: if (v & 0x80) p1ctl = v; else { ppi_bsr(&p1c, v); tone_on = p1c & 1; tone_event(); } return;
        case 0x14: case 0x15: case 0x16: case 0x17: fd_select(v); return;
        case 0x18: wd_command(v); return;
        case 0x19: wd_trk = v; return;
        case 0x1A: wd_sec = v; return;
        case 0x1B: wd_write_data(v); return;
        case 0x1C: case 0x1D: case 0x1E: case 0x1F: if (rom_on && !rom_off){ DBG("[HC] ZAVOFF\n"); rom_off = 2; } return;
        case 0x20: case 0x21: case 0x22: case 0x23: { static int sn; if (v == 0xFF && !sn){ sn = 1; DBGSNAP("DEFMAP FF"); } } defmap[hi >> 4] = v; DBG("[DEFMAP] %02X <- %02X (port %04X)\n", hi >> 4, v, port); return;
        case 0x24: case 0x25: case 0x26: case 0x27: mape[0] = !mape[0]; DBG("[MAP] MAPON -> %d\n", mape[0]); return;
        case 0x28:
#ifdef HC_DEBUG
            { static int done; const char *t = getenv("HC_PA"); if (t && !done && v == (int)strtol(t, 0, 16)){ done = 1; hc_snap("PA"); } }
#endif
            ppa = v; pflp = 0; pfle[0] = 1; DBG("[PFD] on PA %02X pc %04X\n", v, cpu.pc); return;
        case 0x29: ppb = v; return;
        case 0x2A: ppc = v; return;
        case 0x2B: if (v & 0x80) pmctl = v; else ppi_bsr(&ppc, v); return;
        case 0x2C: case 0x2D: case 0x2E: case 0x2F: memset(pfle, 0, sizeof(pfle)); return;
    }
    if (lo < 0x08){ ctc_write(lo >> 2, lo & 3, v); return; }
    if (lo < 0x10){ DBG("[CIO] out %02X %02X\n", lo, v); return; }
    DBG("[IO] out %04X %02X pc %04X\n", port, v, cpu.pc);
}

// ---------------- beh ----------------
static int hc_rd_int(int addr){              // IM2: cteni vektoru = potvrzeni preruseni (jako tns_rd_int na GC)
    tick += 6;
    if (!(ppc & 2)) memset(mape, 0, sizeof(mape));   // BLOCKINTA (PPIMAP PC1) = 0: vypnout mapovani
    memset(pfle, 0, sizeof(pfle));
    return prd(map_addr(addr & 0xFFFF)) | (prd(map_addr((addr + 1) & 0xFFFF)) << 8);
}
static long vsync_t;
static void run_ticks(long long target){
    while (tick < target){
        long long t0 = tick;
        wd_tick();
        if (wd_drq && !wd_nmi_done){ wd_nmi_done = 1; halted = 0; tick += 11; Z80NonMaskableInterrupt(&cpu, NULL); }
        else if (cpu.iff1 && ctc_pending()){
            int v = ctc_irq();
            if (v >= 0){
                // potvrzeni preruseni (IORQ+M1) vypne mapovani a PFD, pokud neni BLOCKINTA (PPIMAP PC1) — jako LOCK na GC;
                // obsluha preruseni tak bezi v zakladni mape, TurboDOS mapu zapina pred RETI pres OUT 24h
                // mapovani se vypina az pri cteni vektoru (hc_rd_int), navratova adresa jde jeste na zasobnik ulohy
                halted = 0; tick += 19; Z80Interrupt(&cpu, v, NULL);
            }
        }
        if (halted){ tick += 4 * 16; for (int i = 0; i < 16; i++) m1_tick(); }
        else {
            Z80Emulate(&cpu, (wd_st & 1) ? 16 : 128, NULL);
            if (cpu.status == Z80_STATUS_HALT) halted = 1;
        }
        ctc_tick((int)(tick - t0));
    }
}
// ---------------- obraz ----------------
static uint16_t pal16[16];
static void paint(void){
    // GRBI jako TNS GC: bit3 G, bit2 R, bit1 B, bit0 jas
    static const uint32_t PAL[16] = { 0x000000, 0x444444, 0x0000cc, 0x0000ff, 0xcc0000, 0xff0000, 0xcc00cc, 0xff00ff,
                                      0x00cc00, 0x00ff00, 0x00cccc, 0x00ffff, 0xcccc00, 0xffff00, 0xcccccc, 0xffffff };
    if (!pal16[15]) for (int i = 0; i < 16; i++) pal16[i] = cr_rgb(PAL[i] >> 16, (PAL[i] >> 8) & 255, PAL[i] & 255);
    static uint8_t col[512], ink[512];
    int vbase = ((~p1c >> 3) & 15) << 15;      // 32K stranka videa: PPI1 PC3-6 = /AG15-/AG18
    for (int y = 0; y < 256; y++){
        int row = y / 12, ln = y % 12;
        if (!(p1c & 0x04)){                     // grafika (PPI1 PC2 = 0), cela 32K stranka
            int adr = vbase + y * 128;
            if (!(p1c & 0x02)){                 // mod 1: 512x256, osmice bodu = atribut (suda) + bitmapa (licha, bit 7 vlevo)
                for (int x = 0; x < 64; x++){
                    int at = prd(adr + x * 2), bd = prd(adr + x * 2 + 1);
                    for (int k = 0; k < 8; k++){ int on = (bd >> (7 - k)) & 1; ink[x * 8 + k] = on; col[x * 8 + k] = on ? at >> 4 : at & 15; }
                }
            } else {                            // mod 2: 256x256, 4 bity na bod, levy bod = dolni pulbajt (ovladac OS: sude x -> RRD/RLD do dolni poloviny)
                for (int x = 0; x < 128; x++){
                    int d = prd(adr + x);
                    col[x * 4] = col[x * 4 + 1] = d & 15; col[x * 4 + 2] = col[x * 4 + 3] = d >> 4;
                    ink[x * 4] = ink[x * 4 + 1] = ink[x * 4 + 2] = ink[x * 4 + 3] = 0;
                }
            }
        }
        else if (row >= 21){ memset(col, 0, 512); memset(ink, 0, 512); }
        else for (int x = 0; x < 64; x++){
            int a = vbase + ((0x7580 + (row * 64 + x) * 2) & 0x7FFF);
            int at = prd(a), ch = prd(a + 1);
            int b = hc08_chargen[((ch << 4) | (11 - ln)) & 0xFFF];
            for (int k = 0; k < 8; k++){ int on = (b >> (7 - k)) & 1; ink[x * 8 + k] = on; col[x * 8 + k] = on ? at >> 4 : at & 15; }
        }
        uint16_t *o = vbuf + y * W;
        for (int x = 0; x < W; x++){
            int a = x * 512 / W, b = (x + 1) * 512 / W, c = col[a];
            for (int k = a; k < b; k++) if (ink[k]){ c = col[k]; break; }
            o[x] = pal16[c & 15];
        }
    }
}

// ---------------- stroj ----------------
static int load_disk(int d, const char *path){
    if (!drv[d].img) drv[d].img = malloc(DSIZE);
    if (!drv[d].img) return 0;
    memset(drv[d].img, 0xE5, DSIZE);
    int n = cr_load_file(path, drv[d].img, DSIZE);
    if (n < BPS * SPT){ free(drv[d].img); drv[d].img = NULL; return 0; }
    snprintf(drv[d].path, sizeof(drv[d].path), "%s", path); drv[d].dirty = 0;
    return 1;
}
static void hc_reset(void){
    rom_on = 1; rom_off = 0; memset(mape, 0, sizeof(mape)); memset(pfle, 0, sizeof(pfle)); pflp = 0; ppa = 0xFF; ppb = 0; ppc = 0; p1c = 0;
    memset(defmap, 0, sizeof(defmap)); memset(mapf, 0, sizeof(mapf));
    fd_sel = -1; wd_st = 0; wd_trk = 0; wd_sec = 1; wd_drq = 0; wd_len = 0; wd_busy_t = 0; wd_type = 1;
    memset(ctc, 0, sizeof(ctc)); ctc_vec[0] = ctc_vec[1] = 0;
    Z80Reset(&cpu); halted = 0;
}
static int autoboot;
static void hc_start(int opt, const char *media){
    (void)opt;
    if (!ram) ram = calloc(1, RAMSZ);
    // tabulka klaves v ROM: hledat zacatek "0D 31 2B 34 00"
    for (int i = 0; i < 4000 && ktab < 0; i++) if (!memcmp(hc08_rom + i, "\x0D\x31\x2B\x34\x00", 5)) ktab = i;
    g_status[0] = 0;
    if (media && media[0] != ':'){ if (load_disk(0, media)) snprintf(g_status, sizeof(g_status), "Disk A ze souboru"); }
    else if (load_disk(0, "/data/app/MAINAPP/csretro/hc08/tns127.img")) snprintf(g_status, sizeof(g_status), "Disk A: TNS-DOS 2.23 (tns127.img)");
    else snprintf(g_status, sizeof(g_status), "Chybi disketa: csretro/hc08/tns127.img");
    zm.rd = hc_rd; zm.rdop = hc_rdop; zm.wr = hc_wr; zm.fetch = hc_fetch; zm.in = hc_in; zm.out = hc_out; zm.rd_int = hc_rd_int;
    hc_reset();
    autoboot = 1;
}
static int key_down_code = -1;           // ascii stisknute klavesy (autoboot / testy)
// znak -> klavesa matice podle tabulky klavesnice TNS-DOS 2.23 (v OS na AB77h: 8 variant na klavesu, +4 Shift,
// +2 Ctrl, +1 zamek). Bit 8 = s klavesou 32, bit 9 = s Ctrl (pozice 27), bit 10 = ve vrstve zamku (velka pismena,
// uvozovky ...; s drzenou klavesou 41); 0xFFFF = neni.
static const uint16_t HC_KEYTAB[128] = {
    0xFFFF, 0x004E, 0x0249, 0x0270, 0x004B, 0x0237, 0x003E, 0x026A, 0x0049, 0x002F, 0x0038, 0x0238, 0x023A, 0x0053, 0x0260, 0x0267,
    0x022E, 0x023E, 0x0272, 0x0231, 0x0273, 0x003B, 0x0268, 0x0233, 0x003A, 0x0279, 0x0022, 0x002E, 0x004A, 0x0023, 0x0048, 0x0021,
    0x0040, 0x007F, 0x045A, 0x0035, 0x0036, 0x0077, 0x006D, 0x0459, 0x0016, 0x0017, 0x0006, 0x0002, 0x0042, 0x0007, 0x0008, 0x000E,
    0x0010, 0x0001, 0x0011, 0x0009, 0x0003, 0x0012, 0x000A, 0x000F, 0x0013, 0x000B, 0x005A, 0x0059, 0x0442, 0x005E, 0x0441, 0x0458,
    0x007E, 0x047A, 0x0469, 0x0470, 0x0432, 0x0437, 0x0471, 0x046A, 0x046B, 0x0466, 0x0462, 0x0463, 0x0443, 0x0461, 0x0460, 0x0467,
    0x0447, 0x047B, 0x0472, 0x0431, 0x0473, 0x046E, 0x0468, 0x0433, 0x0430, 0x0479, 0x046F, 0x005B, 0x0078, 0x0057, 0x0076, 0x005F,
    0x0051, 0x007A, 0x0069, 0x0070, 0x0032, 0x0037, 0x0071, 0x006A, 0x006B, 0x0066, 0x0062, 0x0063, 0x0043, 0x0061, 0x0060, 0x0067,
    0x0047, 0x007B, 0x0072, 0x0031, 0x0073, 0x006E, 0x0068, 0x0033, 0x0030, 0x0079, 0x006F, 0x045B, 0x0478, 0x0457, 0x0451, 0x0050,
};
#define KM_SHIFT 32
#define KM_CTRL  27
#define KM_CAPS  41                       // "velka" vrstva (drzena), OS ji signalizuje LED
static void mat_press(int k){ if (k >= 0 && k < 128) kmat[k >> 3] |= 0x80 >> (k & 7); }
// Znaky ve vrstve "+1" (velka pismena, uvozovky ...) se pisou s drzenou klavesou 41 (OS ji preklapi pri stisku
// i pusteni, takze funguje jako Shift). Shift na displeji / USB = drzena klavesa 41.
static int cap_need;                       // tento snimek je potreba drzena klavesa 41
static void set_key(int code, int down){
    if (!down) return;
    if (code == 0x101){ cap_need = 1; return; }
    if (code == 0x102){ mat_press(KM_CTRL); return; }
    if (code < 0 || code > 127 || HC_KEYTAB[code] == 0xFFFF) return;
    int e = HC_KEYTAB[code];
    mat_press(e & 0x7F);
    if (e & 0x400) cap_need = 1;
    if (e & 0x100) mat_press(KM_SHIFT);
    if (e & 0x200) mat_press(KM_CTRL);
}
int hc_frame_no;
static void hc_frame(void){
    hc_frame_no++;
    snd_t0 = tick; ev_n = 0;
    ev_t[0] = 0; ev_v[0] = (tone_on << 8) | tone_div; ev_n = 1;
    run_ticks(tick + T_FRAME);
    paint();
#ifdef HC_DEBUG
    { static int sf = -2, ff; if (sf == -2){ const char *t = getenv("HC_SNAPF"); sf = t ? atoi(t) : -1; } if (++ff == sf) hc_snap("FRAME"); }
    { static int f; if (++f % 25 == 0) fprintf(stderr, "[F%d] pc %04X sp %04X rom %d ppa %02X ppc %02X p1c %02X pfd %d halt %d\n", f, cpu.pc, cpu.registers.word[Z80_SP], rom_on, ppa, ppc, p1c, pfd_on, halted); }
#endif
}
static const uint16_t *hc_video(void){ return vbuf; }
static void hc_audio(short *out, int n){
    static uint32_t ph;
    const int AMP = 6000;
    int e = 0, cur = ev_v[0];
    for (int i = 0; i < n; i++){
        long t = (long)i * T_FRAME / n;
        while (e < ev_n && ev_t[e] <= t) cur = ev_v[e++];
        if (!(cur >> 8)){ out[i] = 0; continue; }
        int per = 256 - (cur & 0xFF); if (per <= 0) per = 256;
        uint32_t step = (uint32_t)((uint64_t)TONE_CLK * 2147483648u / ((uint64_t)per * SND_RATE));   // pulperioda -> faze
        ph += step;
        out[i] = (ph & 0x80000000u) ? AMP : -AMP;
    }
}

static const CrKey KEYS[] = {
    {0,0,1,"1",'1'},{0,1,1,"2",'2'},{0,2,1,"3",'3'},{0,3,1,"4",'4'},{0,4,1,"5",'5'},{0,5,1,"6",'6'},
    {0,6,1,"7",'7'},{0,7,1,"8",'8'},{0,8,1,"9",'9'},{0,9,1,"0",'0'},{0,10,1,"-",'-'},{0,11,1,"=",'='},
    {1,0,1,"Q",'q'},{1,1,1,"W",'w'},{1,2,1,"E",'e'},{1,3,1,"R",'r'},{1,4,1,"T",'t'},{1,5,1,"Z",'z'},
    {1,6,1,"U",'u'},{1,7,1,"I",'i'},{1,8,1,"O",'o'},{1,9,1,"P",'p'},{1,10,1,"[",'['},{1,11,1,"]",']'},
    {2,0,1,"A",'a'},{2,1,1,"S",'s'},{2,2,1,"D",'d'},{2,3,1,"F",'f'},{2,4,1,"G",'g'},{2,5,1,"H",'h'},
    {2,6,1,"J",'j'},{2,7,1,"K",'k'},{2,8,1,"L",'l'},{2,9,1,";",';'},{2,10,1,":",':'},{2,11,1,"ENT",13},
    {3,0,1,"Y",'y'},{3,1,1,"X",'x'},{3,2,1,"C",'c'},{3,3,1,"V",'v'},{3,4,1,"B",'b'},{3,5,1,"N",'n'},
    {3,6,1,"M",'m'},{3,7,1,",",','},{3,8,1,".",'.'},{3,9,1,"/",'/'},{3,10,1,"BS",8},{3,11,1,"TAB",9},
    {4,0,2,"SHF",0x101,1},{4,2,2,"CTL",0x102,1},{4,4,4,"SPACE",' '},{4,8,1,"ESC",0x1B},{4,9,1,"LF",0x0A},{4,10,1,"+",'+'},{4,11,1,"*",'*'},
    {5,0,1,"<",0x08},{5,1,1,">",0x06},{5,2,1,"^",0x1E},{5,3,1,"v",0x1C},{5,4,1,"?",'?'},{5,5,1,"_",'_'},
    {5,6,1,"(",'('},{5,7,1,")",')'},{5,8,1,"@",'@'},{5,9,1,"\\",'\\'},{5,10,1,"DEL",0x7F},{5,11,1,"\"",'"'},
};
#define NK ((int)(sizeof(KEYS) / sizeof(KEYS[0])))
static void hc_keys(const uint8_t *down, int joy){
    (void)joy;
    memset(kmat, 0, sizeof(kmat));
    cap_need = 0;
    for (int i = 0; i < NK; i++) if (down[i]) set_key(KEYS[i].code, 1);
    if (key_down_code >= 0) set_key(key_down_code, 1);
    {   // klavesa 41 kopiruje potrebu velke vrstvy; kazdy stav drzi aspon 4 snimky (OS ji vyhodnocuje pri stisku
        // i pusteni a nesmi zadnou zmenu prehlednout), ve snimku zmeny se ostatni klavesy jeste nepusti
        static int s41, dwell;
        uint8_t keep[16]; memcpy(keep, kmat, sizeof(kmat));
        if (dwell > 0) dwell--;
        if (cap_need != s41 && dwell == 0){ s41 = cap_need; dwell = 4; memset(kmat, 0, sizeof(kmat)); }
        else if (cap_need != s41) memset(kmat, 0, sizeof(kmat));     // ceka se na zmenu stavu 41
        (void)keep;
        if (s41) mat_press(KM_CAPS);
    }
#ifdef HC_DEBUG
    { static int raw = -2, at, f; if (raw == -2){ const char *t = getenv("HC_RAW"); raw = t ? atoi(t) : -1; t = getenv("HC_RAWAT"); at = t ? atoi(t) : 0; }
      static int raw2 = -2; if (raw2 == -2){ const char *t = getenv("HC_RAW2"); raw2 = t ? atoi(t) : -1; }
      static int rl = -1; if (rl < 0){ const char *t = getenv("HC_RAWLEN"); rl = t ? atoi(t) : 4; }
      f++; if (raw >= 0 && f >= at && f < at + rl) kmat[raw >> 3] |= 0x80 >> (raw & 7);
      static int at2 = -1; if (at2 < 0){ const char *t = getenv("HC_RAW2AT"); at2 = t ? atoi(t) : 0; } if (!at2) at2 = at - 3;
      if (raw2 >= 0 && f >= at2 && f < at2 + 10) kmat[raw2 >> 3] |= 0x80 >> (raw2 & 7); }
#endif
}
static int find_code(int c){ for (int i = 0; i < NK; i++) if (KEYS[i].code == c) return i; return -1; }
static int hc_otg(int code){
    static const char row1[] = "qwertyuiop", row2[] = "asdfghjkl", row3[] = "zxcvbnm";
    switch (code){
        case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return find_code(0x101);
        case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return find_code(0x102);
        case KEY_SPACE: return find_code(' ');
        case KEY_ENTER: case KEY_KPENTER: return find_code(13);
        case KEY_BACKSPACE: return find_code(8);
        case KEY_TAB: return find_code(9);
        case KEY_ESC: return find_code(0x1B);
        case KEY_DELETE: return find_code(0x7F);
        case KEY_LEFT: return find_code(0x08);
        case KEY_RIGHT: return find_code(0x06);
        case KEY_UP: return find_code(0x1E);
        case KEY_DOWN: return find_code(0x1C);
        case KEY_MINUS: return find_code('-');
        case KEY_EQUAL: return find_code('=');
        case KEY_LEFTBRACE: return find_code('[');
        case KEY_RIGHTBRACE: return find_code(']');
        case KEY_SEMICOLON: return find_code(';');
        case KEY_APOSTROPHE: return find_code('"');
        case KEY_COMMA: return find_code(',');
        case KEY_DOT: return find_code('.');
        case KEY_SLASH: return find_code('/');
        case KEY_BACKSLASH: return find_code('\\');
    }
    int ch = 0;
    if (code >= KEY_1 && code <= KEY_9) ch = '1' + code - KEY_1;
    else if (code == KEY_0) ch = '0';
    else if (code >= KEY_Q && code <= KEY_P) ch = row1[code - KEY_Q];
    else if (code >= KEY_A && code <= KEY_L) ch = row2[code - KEY_A];
    else if (code >= KEY_Z && code <= KEY_M) ch = row3[code - KEY_Z];
    if (ch == 'y') ch = 'z'; else if (ch == 'z') ch = 'y';   // ceska klavesnice QWERTZ
    return ch ? find_code(ch) : -1;
}
static const char *hc_opt_name(int i){ (void)i; return "Zavadec FWLP v1.2"; }
static int hc_media(const char *path){
    wd_flush(1);
    if (!load_disk(1, path)) return 0;
    snprintf(g_status, sizeof(g_status), "Disketa v mechanice B (1)");
    return 1;
}
static int hc_save(const char *path){ (void)path; return 0; }
static int hc_load(const char *path){ (void)path; return 0; }
static const char *hc_status(void){ return g_status[0] ? g_status : NULL; }

const Machine m_hc08 = {
    .name = "TNS HC-08", .id = "hc08", .exts = ".img.p32",
    .w = W, .h = H,
    .keys = KEYS, .nkeys = NK, .kb_rows = 6, .kb_cols = 12,
    .key_enter = 35, .key_space = 50,
    .otg_key = hc_otg,
    .opt_title = "ROM", .opt_count = 1, .opt_name = hc_opt_name,
    .start = hc_start, .reset = hc_reset, .frame = hc_frame, .keys_apply = hc_keys,
    .video = hc_video, .audio = hc_audio, .save_state = hc_save, .load_state = hc_load,
    .media_insert = hc_media, .status = hc_status,
    .help1 = "Disk A = system (.img 360K)", .help2 = "Disketa .img: do B v pauze",
};
#ifdef HC_DEBUG
int hc_ring[64], hc_rp; long hc_bw[16]; long hc_inc[256];
static void hc_snap(const char *why){
    char fn[300]; const char *d = getenv("HC_SNAP"); if (!d) return;
    snprintf(fn, sizeof(fn), "%s", d);
    FILE *f = fopen(fn, "wb"); if (f){ fwrite(ram, 1, RAMSZ, f); fclose(f); }
    fprintf(stderr, "[SNAP] %s ppa %02X ppc %02X p1c %02X; posledni M1:", why, ppa, ppc, p1c);
    for (int i = 0; i < 64; i++) fprintf(stderr, " %04X>%04X", hc_ring[(hc_rp + i) & 63] >> 16, hc_ring[(hc_rp + i) & 63] & 0xFFFF); fprintf(stderr, "\n");
}
__attribute__((destructor)) static void hc_dump(void){
    const char *d = getenv("HC_DUMP"); if (!d || !ram) return;
    FILE *f = fopen(d, "wb"); if (f){ fwrite(ram, 1, RAMSZ, f); fclose(f); }
    fprintf(stderr, "[IN porty]"); for (int i = 0; i < 256; i++) if (hc_inc[i]) fprintf(stderr, " %02X:%ld", i, hc_inc[i]); fprintf(stderr, "\n");
    fprintf(stderr, "[BANKW total]"); for (int i = 0; i < 6; i++) fprintf(stderr, " %d:%ld", i, hc_bw[i]); fprintf(stderr, "\n");
    fprintf(stderr, "[DUMP] %s  ppa %02X ppb %02X ppc %02X p1c %02X defmap", d, ppa, ppb, ppc, p1c);
    for (int i = 0; i < 16; i++) fprintf(stderr, " %X", defmap[i]); fprintf(stderr, " mapf");
    for (int i = 0; i < 16; i++) fprintf(stderr, " %X", mapf[i]); fprintf(stderr, "\n");
}
void hc_dbg(void){ fprintf(stderr, "pc %04X rom %d ppa %02X ppc %02X p1c %02X pfd %d m1 %ld\n", cpu.pc, rom_on, ppa, ppc, p1c, pfd_on, nm1); }
#endif
