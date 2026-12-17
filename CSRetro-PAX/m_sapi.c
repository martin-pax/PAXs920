// m_sapi.c — Tesla SAPI-1, sestava V (Libor Lasota) pro CS retro 8bit. GPL-3.0.
// Podle emulatoru SAPIemu (Martin Lukasek, github.com/mlukasek/SAPIemu, GPL-3.0) a jeho popisu karet (docs/desky):
//   JPR-1V   Z80 4 MHz (TURBO), EEPROM: okno ROM 0000-07FF pri BOOT (banka 1 = ECMON IDE-1), OUT 00 = konec BOOT,
//            klavesnice Consul 262.3 na 3212: IN 01 bit 0 = STROBE (aktivni 0, puls 1 ms), IN 02 = kod negovany
//   RAM-1V   64 KB, registr MAP na 63h (bit 6 MAP1, bit 7 MAP2), dira 16 KB na C000 pri MAP1 = H, 2 KB na F800 pri MAP1 = L
//   AND-1V   text 64x20 na F800 pri MAP1 = L, znak 10x24 (font 27C256), jantarova
//   CGA-1V   320x200 na C000 pri MAP1 = MAP2 = H, 2 stranky po 16 KB, registry od 3FC0 (config, STATUS VBI, RAMDAC Bt476)
//   ZRD-1V   RAM disk 4 MB na 60h (60 data s posunem adresy, 61-63 adresa A0-A21) - CP/M a BomberNet
//   MPH-1V   na 50h: 8253 (CLK 55 930,4 Hz), STATUS 53h, joystick 54h, IACK 55h, YM3812 56h/57h (zde jen ton kanalu 0)
//   DPI-1L   sit (B0h/B1h): Repository API + NET, relay ws://api.mzpico.com/net (sapi_net.c)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/input.h>
#include <time.h>
#include <sys/time.h>
#include "machine.h"
#include "z80emu.h"
#include "z80user.h"

#define CPU_HZ   4000000
#define T_FRAME  (CPU_HZ / 50)
#define W 320
#define H 240
#define DISK_SIZE (4 * 1024 * 1024)

extern const unsigned char sapi_eeprom[8192], sapi_font[32768], sapi_disk_z[];
extern const unsigned sapi_disk_z_len, sapi_disk_len;
int cr_inflate(const unsigned char *src, unsigned srclen, unsigned char *dst, unsigned dstlen);

static Z80_STATE cpu;
static long long tick;
static int halted;
static uint16_t vbuf[W * H];
static char g_status[64];

// ---------------- pamet a MAP ----------------
static uint8_t ram[65536];
static int boot, map;                      // map: bit 0 MAP1, bit 1 MAP2
static uint8_t and_vram[2048];
static uint8_t cga[32768], cga_cfg, pal[256][3], dac_addr, dac_step, dac_mask = 0xFF;   // Bt476: maska pixelu (RS=2)
static int cga_vbi; static long long vbi_next;
#define VBI_PERIOD ((long)((long long)CPU_HZ * 800 * 525 / 25175000))      // snimek VGA 59,94 Hz
static uint8_t dbus = 0xFF;                // posledni bajt na sbernici (cteni nicim nebuzene sbernice)

static inline int cga_sel(int a){ return (map & 3) == 3 && (a & 0xC000) == 0xC000; }
static inline int and_sel(int a){ return !(map & 1) && (a & 0xF800) == 0xF800; }
static inline int ram_hole(int a){ return ((map & 1) && (a & 0xC000) == 0xC000) || (!(map & 1) && (a & 0xF800) == 0xF800); }

static void cga_vbi_update(void){ while (tick >= vbi_next){ cga_vbi = 1; vbi_next += VBI_PERIOD; } }
static int mem_rd(int a){
    if (boot && a < 0x800) return sapi_eeprom[0x800 + a];         // propojka BIOS rozpojena: banka 1 (ECMON)
    if (cga_sel(a)){
        int off = a & 0x3FFF, v = cga[(cga_cfg & 2 ? 0x4000 : 0) | off];
        if (off >= 0x3FC0){ cga_vbi_update(); v = (v & 0x7F) | (cga_vbi ? 0x80 : 0); }
        return v;
    }
    if (and_sel(a)) return and_vram[a & 0x7FF];
    if (ram_hole(a)) return dbus;
    return ram[a];
}
static void dac_write(int rs, int v){
    if (rs == 0){ dac_addr = v; dac_step = 0; }
    else if (rs == 1){ pal[dac_addr][dac_step] = v & 0x3F; if (++dac_step == 3){ dac_step = 0; dac_addr++; } }
    else if (rs == 2) dac_mask = v;
}
static void mem_wr(int a, int v){
    if (cga_sel(a)){
        int off = a & 0x3FFF;
        cga[(cga_cfg & 2 ? 0x4000 : 0) | off] = v;
        if (off >= 0x3FC0){
            if (off & 4) dac_write(off & 3, v);
            else { cga_vbi_update(); cga_cfg = v & 0x0F; if (v & 0x80) cga_vbi = 0; }
        }
        return;
    }
    if (and_sel(a)){ and_vram[a & 0x7FF] = v; return; }
    if (ram_hole(a)) return;
    ram[a] = v;
}

// ---------------- klavesnice Consul 262.3 ----------------
static uint8_t kq[64]; static int kq_n;
static int k_data = 0, k_strobe; static long long k_until, k_next; static int k_seen;
static void kq_push(int c){ if (kq_n < 64) kq[kq_n++] = c; }
static void kbd_update(void){
    if (k_strobe && tick >= k_until){
        k_strobe = 0; k_next = tick + CPU_HZ / 50;              // mezera mezi znaky
        if (!k_seen && kq_n < 64){ memmove(kq + 1, kq, kq_n); kq[0] = k_data; kq_n++; }   // program ho prehledl
    }
    if (!k_strobe && kq_n && tick >= k_next){
        k_data = kq[0]; memmove(kq, kq + 1, --kq_n);
        k_strobe = 1; k_seen = 0; k_until = tick + CPU_HZ / 1000;   // STROBE 1 ms
    }
}

// ---------------- RAM disk ZRD-1V ----------------
static uint8_t *disk; static int d_lo, d_mid, d_hi;
static inline long disk_addr(void){ return ((long)(d_hi & 0x3F) << 16) | (d_mid << 8) | d_lo; }

// ---------------- MPH-1V: 8253 + joystick + ton YM3812 ----------------
typedef struct { int count, reload, mode, rw, wlow, wstate, latch, latched, lstate, out, loaded, gate_edge; } Pit;
static Pit pit[3];
static int ien, f1, f2, joy_bits = 0xFF;
static long long pit_acc;                       // zbytek: takty CPU * 559304 (pro 55 930,4 Hz)
static uint8_t ym[256]; static int ym_addr;
static void pit_rise(int n){ if (n == 2) f2 = 1; else if (n == 1) f1 = 1; }
static void pit_clock(int n){
    Pit *p = &pit[n];
    if (!p->loaded) return;
    int was = p->out;
    switch (p->mode){
        case 2:                            // delic: OUT na jeden takt do 0 pri 1, pak znovu nacist
            if (--p->count == 1) p->out = 0;
            else if (p->count <= 0){ p->count = p->reload; p->out = 1; }
            break;
        case 3:                            // obdelnik
            p->count -= 2;
            if (p->count <= 0){ p->out = !p->out; p->count = p->reload; }
            break;
        case 0: default:
            if (p->count > 0 && --p->count == 0) p->out = 1;
            break;
    }
    if (!was && p->out){ pit_rise(n); if (n == 0) pit_clock(1); }   // CLK1 = OUT0 (kaskada)
}
static void pit_advance(long cycles){
    pit_acc += (long long)cycles * 559304;           // 55 930,4 Hz = 559304 / 10
    long per = (long)CPU_HZ * 10;
    while (pit_acc >= per){
        pit_acc -= per;
        if (ien & 0x08) pit_clock(0);
        if (ien & 0x20) pit_clock(2);
    }
}
static int pit_read(int n){
    Pit *p = &pit[n];
    int v = p->latched ? p->latch : (p->count & 0xFFFF);
    int r;
    if (p->rw == 1) r = v & 0xFF;
    else if (p->rw == 2) r = v >> 8;
    else { r = p->lstate ? v >> 8 : v & 0xFF; p->lstate ^= 1; if (!p->lstate) p->latched = 0; return r; }
    p->latched = 0;
    return r;
}
static void pit_write(int n, int v){
    Pit *p = &pit[n];
    int done = 0;
    if (p->rw == 1){ p->reload = v; done = 1; }
    else if (p->rw == 2){ p->reload = v << 8; done = 1; }
    else { if (!p->wstate){ p->wlow = v; p->wstate = 1; } else { p->reload = p->wlow | (v << 8); p->wstate = 0; done = 1; } }
    if (done){
        if (!p->reload) p->reload = 65536;
        p->count = p->reload; p->loaded = 1;
        p->out = p->mode != 0;
    }
}
static void pit_ctrl(int v){
    int n = v >> 6;
    if (n == 3) return;                    // read-back (82C54) - nepouzito
    Pit *p = &pit[n];
    int rw = (v >> 4) & 3;
    if (!rw){ p->latch = p->count & 0xFFFF; p->latched = 1; p->lstate = 0; return; }
    p->rw = rw; p->mode = (v >> 1) & 7; if (p->mode > 5) p->mode -= 4;
    p->wstate = 0; p->lstate = 0; p->latched = 0; p->loaded = 0;
    p->out = p->mode != 0;
}
static int mph_irq(void){ return (f2 && (ien & 0x80)) || (f1 && (ien & 0x40)); }

// ---------------- DSM-1V kanal A (10h-13h): terminal ECMONu ----------------
// stav (11h): 3Fh | bit 7 prijaty znak | bit 6 vysilac volny; data 12h. Vystup jde do textoveho terminalu 64x20,
// ktery se zobrazi misto AND-1V, dokud AND-1V nic neukazuje; vstup = klavesnice (kdyz ECMON cte linku).
static uint8_t term[20][64]; static int term_x, term_y, term_used;
static uint8_t srx[64]; static int srx_n;
static void term_put(int c){
    c &= 0x7F; term_used = 1;
    if (c == 13){ term_x = 0; return; }
    if (c == 10 || term_x >= 64){ term_x = 0; if (++term_y >= 20){ memmove(term, term[1], 19 * 64); memset(term[19], ' ', 64); term_y = 19; } if (c == 10) return; }
    if (c == 8){ if (term_x) term_x--; return; }
    if (c == 12){ memset(term, ' ', sizeof(term)); term_x = term_y = 0; return; }
    if (c < 32) return;
    term[term_y][term_x++] = c;
}

// ---------------- DPI-1L (B0h prikaz/stav, B1h data): Repository API + NET pro BomberNet ----------------
// Podle SAPIemu src/cards/dpi1l.cpp (M. Lukasek). Sit: sapi_net.c (WebSocket na relay v samostatnem procesu).
#define RELAY_HOST "api.mzpico.com"
#define RELAY_PORT 80
int  sapi_link_start(const char *host, int port, const char *path, const char *first);
void sapi_link_close(void);
int  sapi_link_send(const char *line);
int  sapi_link_take(char *out, int max);
int  sapi_link_active(void);
extern int sapi_link_open;
enum { PH_DONE, PH_PARAMRQ, PH_DOUTRQ, PH_PROGRESS };
enum { S_NOLINK, S_READY, S_IN_ROOM, S_RUNNING, S_DESYNC, S_DROPPED, S_SPECTATOR };
#define D_WINDOW 128
static struct {
    int phase, cmd, err, err_code, sts_pos, count, out_pos, len, fmt_pos;
    const char *fmt;
    uint8_t buf[300];
    // NET
    int gstate, slot, members, ready_mask, last_error, slots, nbytes, started, settings_len;
    unsigned seed, start_frame, mask, wbase;
    uint8_t settings[16], have[D_WINDOW], data[D_WINDOW][4][4];
    char code[8];
    int pend_cmd; long pend_since;
    struct { uint8_t from, len, d[32]; } msgq[4]; int mq_head, mq_n;
} dp;
static long ms_now(void){ struct timeval t; gettimeofday(&t, 0); return (long)((t.tv_sec % 1000000) * 1000L + t.tv_usec / 1000); }
static int hexv(char c){ return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int unhex(const char *h, uint8_t *o, int max){ int n = 0; while (n < max && hexv(h[0]) >= 0 && hexv(h[1]) >= 0){ o[n++] = hexv(h[0]) * 16 + hexv(h[1]); h += 2; } return n; }
static void tohex(const uint8_t *d, int n, char *o){ static const char x[] = "0123456789abcdef"; for (int i = 0; i < n; i++){ *o++ = x[d[i] >> 4]; *o++ = x[d[i] & 15]; } *o = 0; }
static const char *jval(const char *l, const char *key){
    char k[24]; snprintf(k, sizeof k, "\"%s\"", key);
    const char *p = strstr(l, k); if (!p) return NULL;
    p += strlen(k); while (*p == ' ') p++; if (*p != ':') return NULL; p++; while (*p == ' ') p++;
    return p;
}
static int jint(const char *l, const char *key, long *v){ const char *p = jval(l, key); if (!p || (*p != '-' && (*p < '0' || *p > '9'))) return 0; *v = strtol(p, NULL, 10); return 1; }
static int jstr(const char *l, const char *key, char *o, int size){ const char *p = jval(l, key); if (!p || *p != '"') return 0; p++; int n = 0; while (*p && *p != '"' && n + 1 < size) o[n++] = *p++; o[n] = 0; return 1; }
static int jtrue(const char *l, const char *key){ const char *p = jval(l, key); return p && !strncmp(p, "true", 4); }

static void d_fail(int c){ dp.err = 1; dp.err_code = c; dp.phase = PH_DONE; }
static void d_output(int n){ dp.phase = PH_DOUTRQ; dp.out_pos = 0; dp.count = n; dp.err = 0; }
static void d_complete(int e, const uint8_t *d, int n){
    if (dp.phase != PH_PROGRESS) return;
    if (e) d_fail(e); else if (n){ memcpy(dp.buf, d, n); d_output(n); } else dp.phase = PH_DONE;
}
static void d_pend_finish(int e, const uint8_t *o, int n){ if (!dp.pend_cmd) return; dp.pend_cmd = 0; d_complete(e, o, n); }
static void d_window_reset(unsigned from){ dp.wbase = from; memset(dp.have, 0, sizeof dp.have); }
static void d_store(unsigned frame, int s, const uint8_t *d, int n){
    if (s >= 4 || frame < dp.wbase || (frame - dp.wbase) >= D_WINDOW) return;
    int i = frame % D_WINDOW; memcpy(dp.data[i][s], d, n > 4 ? 4 : n); dp.have[i] |= 1 << s;
}
static unsigned d_full(void){ return dp.mask ? dp.mask : (1u << dp.slots) - 1u; }
static unsigned d_avail(void){
    if (!dp.started || !d_full()) return 0xFFFF;
    while (dp.wbase != 0xFFFF && (dp.have[dp.wbase % D_WINDOW] & d_full()) == d_full()){ dp.have[dp.wbase % D_WINDOW] = 0; dp.wbase++; }
    return dp.wbase == 0 ? 0xFFFF : (dp.wbase - 1) & 0xFFFF;
}
static void d_leave(void){
    if (sapi_link_active() && sapi_link_open && dp.gstate >= S_IN_ROOM) sapi_link_send("{\"op\":\"leave\"}");
    sapi_link_close();
    dp.gstate = S_NOLINK; dp.slot = 0xFF; dp.started = 0; dp.members = 0; dp.ready_mask = 0; dp.mask = 0; dp.mq_n = 0;
}
static void d_link_lost(void){
    if (dp.gstate >= S_IN_ROOM || dp.pend_cmd) dp.last_error = 9;
    if (dp.gstate >= S_IN_ROOM) dp.gstate = S_DROPPED;
    if (dp.pend_cmd) d_pend_finish(9, NULL, 0);
}
static void d_handle(const char *l){
    char op[16]; long v;
#ifdef SAPI_DEBUG
    fprintf(stderr, "NET< %s\n", l);
#endif
    if (!jstr(l, "op", op, sizeof op)) return;
    if (!strcmp(op, "room")){
        long sl = 0; jint(l, "slot", &sl);
        if (jint(l, "slots", &v) && v >= 1 && v <= 4) dp.slots = v;
        if (jint(l, "bytes", &v) && v >= 1 && v <= 4) dp.nbytes = v;
        char hex[40] = ""; memset(dp.settings, 0, 16); dp.settings_len = 0;
        if (jstr(l, "settings", hex, sizeof hex)) dp.settings_len = unhex(hex, dp.settings, 16);
        char c[8] = ""; if (jstr(l, "code", c, sizeof c)) snprintf(dp.code, sizeof dp.code, "%s", c);
        int spect = sl < 0 || jtrue(l, "spectator");
        dp.slot = spect ? 0xFF : sl; dp.gstate = spect ? S_SPECTATOR : S_IN_ROOM;
        dp.members = 1; dp.ready_mask = 0; dp.started = 0; dp.mask = 0; d_window_reset(0);
        snprintf(g_status, sizeof g_status, "Sit: mistnost %s", dp.code);
        if (dp.pend_cmd == 0xA1){ uint8_t o[6] = { 0, 0, 0, 0, 0x0D, (uint8_t)dp.slot }; memcpy(o, dp.code, 4); d_pend_finish(0, o, 6); }
        else if (dp.pend_cmd == 0xA2){ uint8_t o[20] = { (uint8_t)dp.slot, (uint8_t)dp.slots, (uint8_t)dp.nbytes, (uint8_t)dp.settings_len }; memcpy(o + 4, dp.settings, 16); d_pend_finish(0, o, 20); }
    } else if (!strcmp(op, "members")){
        if (jint(l, "count", &v)) dp.members = v;
        if (jint(l, "ready", &v)) dp.ready_mask = v;
    } else if (!strcmp(op, "start")){
        if (jint(l, "seed", &v)) dp.seed = v;
        dp.start_frame = jint(l, "frame", &v) ? (unsigned)v : 0;
        dp.mask = jint(l, "mask", &v) ? (unsigned)v : 0;
        dp.started = 1; d_window_reset(dp.start_frame);
        if (dp.gstate != S_SPECTATOR) dp.gstate = S_RUNNING;
    } else if (!strcmp(op, "input")){
        long f, sl; char hex[16]; uint8_t d[4] = { 0 };
        if (jint(l, "frame", &f) && jint(l, "slot", &sl) && jstr(l, "data", hex, sizeof hex)) d_store(f, sl, d, unhex(hex, d, 4));
    } else if (!strcmp(op, "desync")) dp.gstate = S_DESYNC;
    else if (!strcmp(op, "dropped")){ dp.gstate = S_DROPPED; dp.started = 0; }
    else if (!strcmp(op, "msg")){
        long from = -1; char hex[70]; jint(l, "from", &from);
        if (dp.mq_n < 4 && jstr(l, "data", hex, sizeof hex)){
            int i = (dp.mq_head + dp.mq_n) % 4; memset(&dp.msgq[i], 0, sizeof dp.msgq[i]);
            dp.msgq[i].from = from < 0 ? 0xFF : from; dp.msgq[i].len = unhex(hex, dp.msgq[i].d, 32); dp.mq_n++;
        }
    } else if (!strcmp(op, "error")){
        if (jint(l, "code", &v)) dp.last_error = v;
        { char t[40] = ""; jstr(l, "text", t, sizeof t); snprintf(g_status, sizeof g_status, "Sit: chyba %d %s", dp.last_error, t); }
        if (dp.pend_cmd) d_pend_finish(dp.last_error ? dp.last_error : 7, NULL, 0);
    }
}
static void d_poll(void){
    char l[600]; int r;
    while ((r = sapi_link_take(l, sizeof l)) != 0){ if (r < 0){ d_link_lost(); break; } d_handle(l); }
    if (dp.pend_cmd && ms_now() - dp.pend_since > 10000){ sapi_link_close(); dp.last_error = 9; d_pend_finish(9, NULL, 0); }
}
static void d_cancel_pending(void){ if (!dp.pend_cmd) return; dp.pend_cmd = 0; d_leave(); }
static void d_net_reset(void){ dp.pend_cmd = 0; d_leave(); dp.last_error = 0; d_complete(0, NULL, 0); }
static const char *d_fmt(int c){
    switch (c){
        case 0x00: return "";
        case 0xA0: return ""; case 0xA1: return "BBBBBBBBBBBBBBBBBBBBBBB"; case 0xA2: return "BBBBS"; case 0xA3: return "";
        case 0xA4: return "B"; case 0xA5: return "BBBBBB"; case 0xA6: return "BB"; case 0xA7: return "BBBB";
        case 0xA8: return "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"; case 0xA9: return "";
    }
    return NULL;
}
static void d_run_net(void){
    const uint8_t *p = dp.buf; uint8_t o[64]; int on = 0, e = 0, pending = 0; char l[256];
    dp.pend_cmd = 0;
    switch (dp.cmd){
        case 0xA0: {
            unsigned av = (dp.gstate == S_RUNNING || dp.gstate == S_SPECTATOR) ? d_avail() : 0xFFFF;
            int fb = (av != 0xFFFF && av + 1 > dp.start_frame) ? (int)(av + 1 - dp.start_frame) : 0;
            o[0] = dp.gstate == S_NOLINK ? S_READY : dp.gstate; o[1] = dp.slot; o[2] = dp.members; o[3] = dp.ready_mask;
            o[4] = 0; o[5] = fb > 255 ? 255 : fb; o[6] = dp.mq_n; o[7] = dp.last_error; on = 8;
            break;
        }
        case 0xA1: {
            unsigned game = p[0] | p[1] << 8, build = p[2] | p[3] << 8;
            if (p[4] < 1 || p[4] > 4 || p[5] < 1 || p[5] > 4){ e = 10; break; }
            d_leave(); dp.slots = p[4]; dp.nbytes = p[5];
            int slen = p[6] > 16 ? 16 : p[6]; char hex[40]; tohex(p + 7, slen, hex);
            char path[96]; snprintf(path, sizeof path, "/net?game=%u&create=1", game);
            snprintf(l, sizeof l, "{\"op\":\"create\",\"game\":%u,\"build\":%u,\"slots\":%u,\"bytes\":%u,\"settings\":\"%s\"}", game, build, p[4], p[5], hex);
            dp.pend_cmd = 0xA1; dp.pend_since = ms_now();
            
#ifdef SAPI_DEBUG
            fprintf(stderr, "NET> %s %s\n", path, l);
#endif
            if (sapi_link_start(RELAY_HOST, RELAY_PORT, path, l)){ dp.pend_cmd = 0; dp.last_error = 9; e = 9; break; }
            snprintf(g_status, sizeof g_status, "Sit: zakladam mistnost...");
            pending = 1;
            break;
        }
        case 0xA2: {
            unsigned game = p[0] | p[1] << 8, build = p[2] | p[3] << 8;
            char c[8]; int n = 0;
            for (const uint8_t *q = p + 4; *q; q++){
                if (n == 7 || !((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9'))){ n = 99; break; }
                c[n++] = (*q >= 'a' && *q <= 'z') ? *q - 32 : *q;
            }
            if (n == 0 || n > 7){ e = 10; break; }
            c[n] = 0;
            d_leave();
            char path[96]; snprintf(path, sizeof path, "/net?game=%u&code=%s", game, c);
            snprintf(l, sizeof l, "{\"op\":\"join\",\"game\":%u,\"build\":%u,\"code\":\"%s\"}", game, build, c);
            dp.pend_cmd = 0xA2; dp.pend_since = ms_now();
            
#ifdef SAPI_DEBUG
            fprintf(stderr, "NET> %s %s\n", path, l);
#endif
            if (sapi_link_start(RELAY_HOST, RELAY_PORT, path, l)){ dp.pend_cmd = 0; dp.last_error = 9; e = 9; break; }
            snprintf(g_status, sizeof g_status, "Sit: pripojuji %s...", c);
            pending = 1;
            break;
        }
        case 0xA3: if (dp.gstate < S_IN_ROOM){ e = 8; break; } d_leave(); break;
        case 0xA4: {
            if (dp.gstate != S_IN_ROOM && dp.gstate != S_RUNNING){ e = 8; break; }
            snprintf(l, sizeof l, "{\"op\":\"ready\",\"ready\":%u}", p[0] ? 1 : 0); sapi_link_send(l);
            memset(o, 0xFF, 4);
            if (dp.started){ o[0] = dp.seed; o[1] = dp.seed >> 8; o[2] = dp.start_frame; o[3] = dp.start_frame >> 8; }
            on = 4; break;
        }
        case 0xA5: {
            if (dp.gstate != S_RUNNING){ e = 8; break; }
            unsigned f = p[0] | p[1] << 8; char hex[12]; tohex(p + 2, dp.nbytes, hex);
            snprintf(l, sizeof l, "{\"op\":\"input\",\"frame\":%u,\"data\":\"%s\"}", f, hex);
            if (!sapi_link_send(l)){ e = 11; break; }
            d_store(f, dp.slot, p + 2, dp.nbytes);
            break;
        }
        case 0xA6: {
            if (dp.gstate != S_RUNNING && dp.gstate != S_SPECTATOR){ e = 8; break; }
            unsigned f = p[0] | p[1] << 8, av = d_avail();
            o[0] = av; o[1] = av >> 8; on = 2;
            int ok = av != 0xFFFF && f <= av && ((f + D_WINDOW) & 0xFFFF) > dp.wbase;
            for (int sl = 0; sl < dp.slots; sl++) for (int b = 0; b < dp.nbytes; b++) o[on++] = ok ? dp.data[f % D_WINDOW][sl][b] : 0;
            break;
        }
        case 0xA7:
            if (dp.gstate != S_RUNNING){ e = 8; break; }
            snprintf(l, sizeof l, "{\"op\":\"hash\",\"frame\":%u,\"hash\":%u}", p[0] | p[1] << 8, p[2] | p[3] << 8); sapi_link_send(l);
            break;
        case 0xA8: {
            if (dp.gstate < S_IN_ROOM){ e = 8; break; }
            char hex[70]; tohex(p + 2, p[1] > 32 ? 32 : p[1], hex);
            snprintf(l, sizeof l, "{\"op\":\"msg\",\"to\":%d,\"data\":\"%s\"}", p[0] == 0xFF ? -1 : p[0], hex); sapi_link_send(l);
            break;
        }
        case 0xA9:
            memset(o, 0, 34); o[0] = 0xFF;
            if (dp.mq_n){ o[0] = dp.msgq[dp.mq_head].from; o[1] = dp.msgq[dp.mq_head].len; memcpy(o + 2, dp.msgq[dp.mq_head].d, 32); dp.mq_head = (dp.mq_head + 1) % 4; dp.mq_n--; }
            on = 34; break;
        default: e = 1;
    }
    if (pending){ dp.phase = PH_PROGRESS; dp.err = 0; }
    else if (e) d_fail(e);
    else if (on){ memcpy(dp.buf, o, on); d_output(on); }
}
static void d_post(int c){
    if (c == 0x00){ d_net_reset(); return; }
    if (c >= 0xA0 && c <= 0xA9) d_run_net(); else d_fail(1);
}
static void d_command(int c){
    dp.sts_pos = 0;
    if (c == 0x03) return;                                   // STSR
    if (dp.phase == PH_PROGRESS) d_cancel_pending();
    dp.cmd = c; dp.err = 0; dp.err_code = 0; dp.phase = PH_DONE; dp.len = 0;
    const char *f = d_fmt(c);
    if (f){
        if (*f){ dp.phase = PH_PARAMRQ; dp.fmt = f; dp.fmt_pos = 0; dp.len = 0; int st = 0; for (const char *q = f; *q; q++) st += *q == 'S'; dp.count = 255 - st; }
        else d_post(c);
        return;
    }
    switch (c){
        case 0x01: case 0x04: break;
        case 0x05: { int n = snprintf((char *)dp.buf, sizeof dp.buf, "DPI-1L v0.5.3 (PAX)"); dp.buf[n++] = 0x0D; d_output(n); break; }
        case 0x06: dp.buf[0] = 0; dp.buf[1] = 5; dp.buf[2] = 'D'; dp.buf[3] = 1; d_output(4); break;   // REVD
        case 0x11: dp.buf[0] = 0; d_output(1); break;
        case 0x93: dp.buf[0] = 3; d_output(1); break;                                                // WIFISTATUS: pripojeno
        case 0x95: memset(dp.buf, 0, 16); dp.buf[0] = 1; dp.buf[1] = 1; dp.buf[2] = 4; dp.buf[3] = 0x01 | 0x08; d_output(16); break;   // INFO: Wi-Fi + NET
        default: d_fail(1);
    }
}
static void d_data_out(int v){
    dp.sts_pos = 0;
    if (dp.phase != PH_PARAMRQ){ if (!dp.err) d_fail(0x0A); return; }
    char f = dp.fmt[dp.fmt_pos];
    if (f == 'B'){ dp.buf[dp.len++] = v; dp.count--; dp.fmt_pos++; }
    else if (v >= 0x20){ if (dp.len < 250) dp.buf[dp.len++] = v; dp.count--; }
    else { dp.buf[dp.len++] = 0; dp.fmt_pos++; }
    dp.err = 0;
    if (dp.count == 0){ d_fail(0x0B); return; }
    if (dp.fmt[dp.fmt_pos] == 0){ dp.phase = PH_DONE; d_post(dp.cmd); }
}
static int d_data_in(void){
    dp.sts_pos = 0;
    if (dp.phase == PH_DOUTRQ){ int v = dp.buf[dp.out_pos++]; if (--dp.count == 0) dp.phase = PH_DONE; dp.err = 0; return v; }
    d_fail(0x0A); return 0;
}
static int d_status(void){
    int v;
    switch (dp.sts_pos){
        case 0: v = 0; if (dp.phase == PH_PARAMRQ) v |= 0x01; if (dp.phase == PH_DOUTRQ) v |= 0x02; if (dp.phase == PH_PROGRESS) v |= 0x40; if (dp.err) v |= 0x80; break;
        case 1: v = dp.cmd; break;
        case 2: v = dp.err ? dp.err_code : (dp.phase == PH_PARAMRQ || dp.phase == PH_DOUTRQ) ? dp.count : 0; break;
        case 3: v = 0; break;
        default: return 0;
    }
    dp.sts_pos++;
    return v;
}
static void dpi_init(void){ sapi_link_close(); memset(&dp, 0, sizeof dp); dp.slot = 0xFF; dp.slots = 2; dp.nbytes = 1; }

// ---------------- I/O ----------------
static long io_cnt[256], io_wcnt[256];
static int sp_in(int port){
    tick += 4; io_cnt[port & 0xFF]++;
    int p = port & 0xFF, v = 0xFF;
    switch (p){
        case 0x01: kbd_update(); if (k_strobe) k_seen = 1; v = 0xFE | (k_strobe ? 0 : 1); break;
        case 0x02: v = (~k_data) & 0xFF; break;
        case 0x03: v = 0xFF; break;
        case 0x10: case 0x14: v = 0xFF; break;                         // modem: nic pripojeno
        case 0x11: v = 0x3F | 0x40 | (srx_n ? 0x80 : 0); break;
        case 0x12: if (srx_n){ v = srx[0]; memmove(srx, srx + 1, --srx_n); } else v = 0; break;
        case 0x15: v = 0x3F | 0x40; break;
        case 0x16: v = 0; break;
        case 0x60: v = disk ? disk[disk_addr()] : 0xFF; d_lo = (d_lo + 1) & 0xFF; break;
        case 0x61: d_lo = 0xFF; v = 0xFF; break;
        case 0x62: d_mid = 0xFF; v = 0xFF; break;
        case 0x63: d_hi = 0xFF; v = 0xFF; break;
        case 0x50: case 0x51: case 0x52: v = pit_read(p - 0x50); break;
        case 0x53: v = (f2 ? 0x80 : 0) | (f1 ? 0x40 : 0) | (pit[2].out ? 0x20 : 0) | (pit[1].out ? 0x10 : 0) | (pit[0].out ? 0x08 : 0); break;
        case 0x54: v = 0xC0 | (joy_bits & 0x3F); break;
        case 0x55: v = 0xFF; break;
        case 0x56: v = 0x06; break;        // YM3812 stav (bez preruseni)
        case 0xB0: d_poll(); v = d_status(); break;
        case 0xB1: d_poll(); v = d_data_in(); break;
        default: v = p; break;             // nicim nebuzena sbernice: posledni bajt (cislo portu u IN A,(n))
    }
    dbus = v;
    return v;
}
static void sp_out(int port, int v, int elapsed){
    (void)elapsed;
    tick += 4; io_wcnt[port & 0xFF]++;
#ifdef SAPI_DEBUG
    if (((port & 0xFF) >= 0x50 && (port & 0xFF) <= 0x55) && getenv("SAPI_IOLOG")) fprintf(stderr, "[OUT] %02X <- %02X\n", port & 0xFF, v & 0xFF);
#endif
    int p = port & 0xFF;
    v &= 0xFF; dbus = v;
    switch (p){
        case 0x00: boot = 0; break;
        case 0x12: term_put(v); break;
        case 0x60: if (disk) disk[disk_addr()] = v; d_lo = (d_lo + 1) & 0xFF; break;
        case 0x61: d_lo = v; break;
        case 0x62: d_mid = v; break;
        case 0x63: d_hi = v; map = ((v >> 6) & 1) | (((v >> 7) & 1) << 1); break;   // ZRD-1V A16-A21 i MAP registr RAM-1V
        case 0x50: case 0x51: case 0x52: pit_write(p - 0x50, v); break;
        case 0x53: pit_ctrl(v); break;
        case 0x54: ien = v; break;
        case 0x55: if (v & 0x80) f2 = 0; if (v & 0x40) f1 = 0; break;
        case 0x56: ym_addr = v; break;
        case 0x57: ym[ym_addr] = v; break;
        case 0xB0: if (v != 0x03 && dp.phase == PH_PROGRESS) d_cancel_pending(); d_poll(); d_command(v); break;
        case 0xB1: d_poll(); d_data_out(v); break;
    }
}
static int sp_fetch(int a){ tick += 4; int v = mem_rd(a); dbus = v; return v; }
static int sp_rd(int a){ tick += 3; int v = mem_rd(a); dbus = v; return v; }
static void sp_wr(int a, int v){ tick += 3; dbus = v; mem_wr(a, v); }

// ---------------- beh ----------------
static void run_ticks(long long target){
    while (tick < target){
        long long t0 = tick;
        if (cpu.iff1 && mph_irq()){ halted = 0; tick += 13; Z80Interrupt(&cpu, 0xFF, NULL); }
        if (halted) tick += 64;
        else {
            Z80Emulate(&cpu, 200, NULL);
            if (cpu.status == Z80_STATUS_HALT) halted = 1;
        }
        pit_advance(tick - t0);
        kbd_update();
    }
}

// ---------------- obraz ----------------
static uint8_t glyph[256][24][10];         // znaky AND-1V 10x24 (predpocitane)
static void make_glyphs(void){
    for (int code = 0; code < 256; code++)
        for (int m = 0; m < 24; m++){
            int line = m >> 1, idx = line < 6 ? line + 2 : line + 4;
            for (int half = 0; half < 2; half++){
                int addr = 0x4000 | (m & 1) << 13 | half << 12 | code << 4 | idx;
                int bits = sapi_font[addr & 0x7FFF];
                for (int x = 0; x < 5; x++) glyph[code][m][half * 5 + x] = (bits & (0x08 << x)) != 0;
            }
        }
}
static void paint_text(void){
    uint16_t on = cr_rgb(255, 176, 0), off = 0;
    int use_term = 0;
    if (term_used){ use_term = 1; for (int i = 0; i < 64 * 20; i++) if (and_vram[i] != ' ' && and_vram[i]){ use_term = 0; break; } }
    for (int row = 0; row < 20; row++)
        for (int col = 0; col < 64; col++){
            int code = use_term ? term[row][col] : and_vram[row * 64 + col];
            for (int y = 0; y < 12; y++){
                uint16_t *o = vbuf + (row * 12 + y) * W + col * 5;
                for (int x = 0; x < 5; x++){
                    int b = glyph[code][2 * y][2 * x] | glyph[code][2 * y][2 * x + 1] | glyph[code][2 * y + 1][2 * x] | glyph[code][2 * y + 1][2 * x + 1];
                    o[x] = b ? on : off;
                }
            }
        }
}
static void paint_cga(void){
    uint16_t rgb[256];
    for (int i = 0; i < 256; i++){ int j = i & dac_mask; rgb[i] = cr_rgb(pal[j][0] << 2 | pal[j][0] >> 4, pal[j][1] << 2 | pal[j][1] >> 4, pal[j][2] << 2 | pal[j][2] >> 4); }
    const uint8_t *page = cga + (cga_cfg & 1 ? 0x4000 : 0);
    int cgam = (cga_cfg & 4) != 0;
    memset(vbuf, 0, W * 20 * 2); memset(vbuf + W * 220, 0, W * 20 * 2);
    for (int y = 0; y < 200; y++){
        uint16_t *o = vbuf + (y + 20) * W;
        const uint8_t *line = page + y * 80;
        for (int x = 0; x < 80; x++){
            int b = line[x];
            for (int px = 0; px < 4; px++){
                int low = (cgam ? b << px : b) & 0x0F, p0 = (b >> (7 - px)) & 1;
                *o++ = rgb[(y >> 5) << 5 | low << 1 | p0];
            }
        }
    }
}

// ---------------- stroj ----------------
static int autoboot;                       // 0 nic, jinak snimkovy citac automatickeho startu BomberNetu
static int opt_sel;
static void sp_reset(void){
    boot = 1; map = 0; cga_cfg = 0; d_lo = d_mid = d_hi = 0;
    memset(pit, 0, sizeof(pit)); ien = 0; f1 = f2 = 0; pit_acc = 0;
    memset(ym, 0, sizeof(ym)); kq_n = 0; k_strobe = 0; k_next = 0;
    d_net_reset();
    Z80Reset(&cpu); halted = 0;
    vbi_next = tick + VBI_PERIOD;
    autoboot = opt_sel == 0 ? 1 : 0;
}
static void sp_start(int opt, const char *media){
    (void)media;
    static int init;
    if (!init){ make_glyphs(); init = 1; }
    opt_sel = opt;
    g_status[0] = 0;
    memset(ram, 0, sizeof(ram)); memset(and_vram, ' ', sizeof(and_vram)); memset(term, ' ', sizeof(term)); term_x = term_y = term_used = 0; srx_n = 0; memset(cga, 0, sizeof(cga)); memset(pal, 0, sizeof(pal)); dac_mask = 0xFF;
    dpi_init();
    if (!disk) disk = malloc(DISK_SIZE);
    if (disk){
        memset(disk, 0xE5, DISK_SIZE);
        if (!sapi_disk_z_len || cr_inflate(sapi_disk_z, sapi_disk_z_len, disk, DISK_SIZE) < 0)
            snprintf(g_status, sizeof(g_status), "RAM disk s CP/M neni zabudovany");
    }
    zm.rd = sp_rd; zm.rdop = NULL; zm.wr = sp_wr; zm.fetch = sp_fetch; zm.in = sp_in; zm.out = sp_out; zm.rd_int = NULL; zm_stop = 0;
    sp_reset();
}
static void type_str(const char *s){ while (*s) kq_push((unsigned char)*s++); }
static void sp_frame(void){
    if (autoboot){                         // ECMON: volba 3 = CP/M z RAM disku, pak BOMBNET
        autoboot++;
        if (autoboot == 100) type_str("3");
        if (autoboot == 220){ type_str("BOMBNET\r"); autoboot = 0; snprintf(g_status, sizeof(g_status), "CP/M: BOMBNET"); }
    }
    run_ticks(tick + T_FRAME);
    if ((map & 3) == 3) paint_cga(); else paint_text();
#ifdef SAPI_DEBUG
    { static int dumped; if (!dumped && getenv("SAPI_DUMP")){ static int fr; if (++fr == (getenv("SAPI_DUMPF") ? atoi(getenv("SAPI_DUMPF")) : 150)){ FILE *fo = fopen(getenv("SAPI_DUMP"), "wb"); fwrite(ram, 1, 65536, fo); fclose(fo); dumped = 1; } } }
    { static int f; if (++f % 250 == 0){ fprintf(stderr, "[IO in]"); for (int i = 0; i < 256; i++) if (io_cnt[i]) fprintf(stderr, " %02X:%ld", i, io_cnt[i]); fprintf(stderr, " out"); for (int i = 0; i < 256; i++) if (io_wcnt[i]) fprintf(stderr, " %02X:%ld", i, io_wcnt[i]); fprintf(stderr, " f2 %d ien %02X cfg %X\n", f2, ien, cga_cfg); int nz = 0; for (int i = 0; i < 256; i++) if (pal[i][0] | pal[i][1] | pal[i][2]) nz++; fprintf(stderr, "[PAL] nenulovych %d; radky CGA s daty:", nz); for (int y = 0; y < 200; y += 8){ int any = 0; for (int x = 0; x < 80; x++) if (cga[(cga_cfg & 1 ? 0x4000 : 0) + y * 80 + x]) any = 1; fprintf(stderr, "%c", any ? '#' : '.'); } fprintf(stderr, "\n"); }
      if (f % 50 == 0){ fprintf(stderr, "[F%d] pc %04X sp %04X boot %d map %d iff %d halt %d\n", f, cpu.pc, cpu.registers.word[Z80_SP], boot, map, cpu.iff1, halted);
        for (int r = 0; r < 20; r++){ char l[65]; int any = 0; for (int c = 0; c < 64; c++){ int ch = and_vram[r * 64 + c]; l[c] = ch >= 32 && ch < 127 ? ch : '.'; if (ch != ' ') any = 1; } l[64] = 0; if (any) fprintf(stderr, "  |%s|\n", l); } } }
#endif
}
static const uint16_t *sp_video(void){ return vbuf; }
static void sp_audio(short *out, int n){
    static uint32_t ph;
    int fnum = ym[0xA0] | (ym[0xB0] & 3) << 8, block = (ym[0xB0] >> 2) & 7, on = ym[0xB0] & 0x20;
    if (!on || !fnum){ memset(out, 0, n * sizeof(short)); return; }
    double f = (double)fnum * 49716.0 / (double)(1 << (20 - block));
    uint32_t step = (uint32_t)(f * 4294967296.0 / SND_RATE);
    for (int i = 0; i < n; i++){ ph += step; out[i] = (ph & 0x80000000u) ? 3000 : -3000; }
}

// klavesnice: kody Consul 262.3 (LAT: ASCII, sipky C1-C4, BREAK 84h)
static const CrKey KEYS[] = {
    {0,0,1,"1",'1'},{0,1,1,"2",'2'},{0,2,1,"3",'3'},{0,3,1,"4",'4'},{0,4,1,"5",'5'},{0,5,1,"6",'6'},
    {0,6,1,"7",'7'},{0,7,1,"8",'8'},{0,8,1,"9",'9'},{0,9,1,"0",'0'},{0,10,1,"-",'-'},{0,11,1,"=",'='},
    {1,0,1,"Q",'Q'},{1,1,1,"W",'W'},{1,2,1,"E",'E'},{1,3,1,"R",'R'},{1,4,1,"T",'T'},{1,5,1,"Y",'Y'},
    {1,6,1,"U",'U'},{1,7,1,"I",'I'},{1,8,1,"O",'O'},{1,9,1,"P",'P'},{1,10,1,"[",'['},{1,11,1,"]",']'},
    {2,0,1,"A",'A'},{2,1,1,"S",'S'},{2,2,1,"D",'D'},{2,3,1,"F",'F'},{2,4,1,"G",'G'},{2,5,1,"H",'H'},
    {2,6,1,"J",'J'},{2,7,1,"K",'K'},{2,8,1,"L",'L'},{2,9,1,";",';'},{2,10,1,":",':'},{2,11,1,"ENT",13},
    {3,0,1,"Z",'Z'},{3,1,1,"X",'X'},{3,2,1,"C",'C'},{3,3,1,"V",'V'},{3,4,1,"B",'B'},{3,5,1,"N",'N'},
    {3,6,1,"M",'M'},{3,7,1,",",','},{3,8,1,".",'.'},{3,9,1,"/",'/'},{3,10,1,"BS",8},{3,11,1,"ESC",0x1B},
    {4,0,2,"CTL",0x200,1},{4,2,2,"SHF",0x100,1},{4,4,4,"SPACE",' '},{4,8,1,"<",0xC4},{4,9,1,">",0xC3},{4,10,1,"^",0xC1},{4,11,1,"v",0xC2},
};
#define NK ((int)(sizeof(KEYS) / sizeof(KEYS[0])))
static int find_code(int c){ for (int i = 0; i < NK; i++) if (KEYS[i].code == c) return i; return -1; }
static int with_mods(int c, int sh, int ct){
    if (c >= 'A' && c <= 'Z'){ if (ct) return c & 0x1F; return sh ? c + 32 : c; }
    if (sh){ static const char *from = "1234567890-=[];,./", *to = "!\"#$%&'()_+{}+<>?"; const char *p = strchr(from, c); if (p) return to[p - from]; }
    return c;
}
static void sp_keys(const uint8_t *down, int joy){
    static int prev = -1, hold;
    int sh = 0, ct = 0, cur = -1;
    for (int i = 0; i < NK; i++) if (down[i]){
        int c = KEYS[i].code;
        if (c == 0x100) sh = 1; else if (c == 0x200) ct = 1; else cur = c;
    }
    if (cur >= 0){
        if (cur != prev){ kq_push(with_mods(cur, sh, ct)); hold = 0; }
        else if (++hold > 25 && (hold & 3) == 0 && kq_n < 2) kq_push(with_mods(cur, sh, ct));
    }
    prev = cur;
    // PIN pad = joystick Atari na MPH-1V (aktivni 0: D0 dolu, D1 nahoru, D2 vpravo, D3 vlevo, D4 palba)
    int j = 0x3F;
    if (joy & 1) j &= ~0x04;
    if (joy & 2) j &= ~0x08;
    if (joy & 4) j &= ~0x01;
    if (joy & 8) j &= ~0x02;
    if (joy & 16) j &= ~0x10;
    joy_bits = j;
}
static int sp_otg(int code){
    static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
    switch (code){
        case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return find_code(0x100);
        case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return find_code(0x200);
        case KEY_SPACE: return find_code(' ');
        case KEY_ENTER: case KEY_KPENTER: return find_code(13);
        case KEY_BACKSPACE: return find_code(8);
        case KEY_ESC: return find_code(0x1B);
        case KEY_LEFT: return find_code(0xC4);
        case KEY_RIGHT: return find_code(0xC3);
        case KEY_UP: return find_code(0xC1);
        case KEY_DOWN: return find_code(0xC2);
        case KEY_MINUS: return find_code('-');
        case KEY_EQUAL: return find_code('=');
        case KEY_LEFTBRACE: return find_code('[');
        case KEY_RIGHTBRACE: return find_code(']');
        case KEY_SEMICOLON: return find_code(';');
        case KEY_APOSTROPHE: return find_code(':');
        case KEY_COMMA: return find_code(',');
        case KEY_DOT: return find_code('.');
        case KEY_SLASH: return find_code('/');
    }
    int ch = 0;
    if (code >= KEY_1 && code <= KEY_9) ch = '1' + code - KEY_1;
    else if (code == KEY_0) ch = '0';
    else if (code >= KEY_Q && code <= KEY_P) ch = row1[code - KEY_Q];
    else if (code >= KEY_A && code <= KEY_L) ch = row2[code - KEY_A];
    else if (code >= KEY_Z && code <= KEY_M) ch = row3[code - KEY_Z];
    return ch ? find_code(ch) : -1;
}
static const char *sp_opt_name(int i){ return i == 0 ? "BomberNet (CP/M z RAM disku)" : "ECMON"; }
static int sp_media(const char *path){ (void)path; return 0; }
static int sp_save(const char *path){ (void)path; return 0; }
static int sp_load(const char *path){ (void)path; return 0; }
static const char *sp_status(void){ return g_status[0] ? g_status : NULL; }

const Machine m_sapi = {
    .name = "SAPI-1", .id = "sapi", .exts = ".com.hex",
    .w = W, .h = H,
    .keys = KEYS, .nkeys = NK, .kb_rows = 5, .kb_cols = 12,
    .key_enter = 35, .key_space = 50,
    .otg_key = sp_otg,
    .opt_title = "Start", .opt_count = 2, .opt_name = sp_opt_name,
    .start = sp_start, .reset = sp_reset, .frame = sp_frame, .keys_apply = sp_keys,
    .video = sp_video, .audio = sp_audio, .save_state = sp_save, .load_state = sp_load,
    .media_insert = sp_media, .status = sp_status,
    .help1 = "PIN pad = joystick MPH-1V", .help2 = "ECMON: 3 = CP/M z RAM disku",
};
