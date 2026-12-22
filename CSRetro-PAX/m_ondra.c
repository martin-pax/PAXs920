// m_ondra.c — Tesla Ondra SPO 186 pro CS retro 8bit.
// Prevod webuletoru ondraspo186 (ondra.js, MIT, viz licence/): pamet + strankovani MP0/MP1, dve EPROM patice
// (zrcadleni 2/4 KB), video 320 x N radku s prokladanym adresovanim VRAM (pocet radku z 8253 pres IN A,(C)),
// casovani (INT, 5120 T do obrazove DMA, DMA krati pridel CPU), klavesnice $E000-$E009, joystick,
// tonovy multivibrator + kazetovy vystup, Melodik SN76489 (4 MHz), TAP pres vstup magnetofonu, BIN loader.
// CPU = z80emu.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <linux/input.h>
#include "machine.h"
#include "z80emu.h"
#include "z80user.h"

#define CPU_HZ 2000000
#define FRAME_T (312 * 128)
#define VIDEO_START_T (40 * 128)
#define W 320
#define H 256

extern const unsigned char ondra_vili_v27_a[], ondra_vili_v27_b[], ondra_vili_v25_a[], ondra_vili_v25_b[],
    ondra_tesla_v5_a[], ondra_tesla_v5_b[], ondra_basicexp_v5_a[], ondra_basicexp_v5_b[], ondra_plus_a[], ondra_plus_b[];
extern const unsigned ondra_vili_v27_a_len, ondra_vili_v27_b_len, ondra_vili_v25_a_len, ondra_vili_v25_b_len,
    ondra_tesla_v5_a_len, ondra_tesla_v5_b_len, ondra_basicexp_v5_a_len, ondra_basicexp_v5_b_len, ondra_plus_a_len, ondra_plus_b_len;
extern const unsigned char ondra_demo[]; extern const unsigned ondra_demo_len;

static Z80_STATE cpu;
static int halted;
static uint8_t mem[0x10000], rom[0x4000];
static uint8_t io[256];
static int port0A, port09, melodik_stb, video_en, mp1, iosel, sel8253, nroz;
static int cas_out, tone;
static Psg psg;
static int busy_t;                 // zbyvajici takty BUSY Melodiku
static uint16_t addr_fb[H * 40];
static uint16_t vbuf[W * H];
static int frame_t;                // takty od zacatku snimku (pred aktualnim Z80Emulate)
static int chunk_t;                // takty od zacatku aktualniho Z80Emulate (pro zvuk z OUT)
static int g_rom;
static char g_status[48];
// BIN: zavest po ~2 s od startu ROM
static uint8_t *bin_data; static int bin_len, bin_wait;

// ---------------- kazeta TAP ----------------
#define TAP_HALF 407
static uint8_t *tbits; static int tnbits, t_half, t_rem, t_state, t_motor, tape_in = 1;
enum { T_EMPTY, T_STOPPED, T_ARMED, T_PLAYING, T_DONE };

// ---------------- zvuk: udalosti v ramci snimku ----------------
#define NEV 4096
static int ev_t[NEV], ev_v[NEV], nev;      // v = tone<<1 | cas | tape bity (jako JS packed)
static int snd_packed, snd_frame_len = FRAME_T;
static void snd_event(void){
    int packed = (t_state == T_PLAYING ? 0x10 | (tape_in ? 0x20 : 0) : 0) | ((tone & 7) << 1) | (cas_out & 1);
    if (packed == snd_packed) return;
    snd_packed = packed;
    if (nev < NEV){ ev_t[nev] = frame_t + chunk_t; ev_v[nev] = packed; nev++; }
}

static void tape_level(int lv){ if (tape_in != lv){ tape_in = lv; snd_event(); } }
static void tape_transport(void){
    if (t_state != T_ARMED && t_state != T_PLAYING) return;
    t_state = t_motor ? T_PLAYING : T_ARMED;
    if (!t_motor) tape_level(1);
}
static void tape_rewind(void){
    if (!tbits) return;
    t_half = 0; t_rem = 0; t_state = T_ARMED; tape_level(1); tape_transport();
}
static void tape_advance(int t){
    if (t_state != T_PLAYING) return;
    while (t > 0){
        if (!t_rem){
            if (t_half >= tnbits * 2){ t_state = T_DONE; tape_level(1); return; }
            tape_level(tbits[t_half >> 1] ^ (t_half & 1));
            t_half++; t_rem = TAP_HALF;
        }
        if (t < t_rem){ t_rem -= t; return; }
        t -= t_rem; t_rem = 0;
    }
}
static int tap_insert(const uint8_t *b, int n){
    // overit bloky: 'H' hlavicka 25 B (typ 'D' na [16], soucet [24]) + 'D' data + soucet, mezi nimi LF/CR
    int pos = 0, cap = 0, nb = 0;
    uint8_t *bits = NULL;
#define EMIT(bit) do { if (nb >= cap){ cap = cap ? cap * 2 : 65536; uint8_t *nb_ = realloc(bits, cap); if (!nb_){ free(bits); return 0; } bits = nb_; } bits[nb++] = (bit); } while (0)
#define RAW(v) do { for (int i_ = 0; i_ < 8; i_++) EMIT(((v) >> i_) & 1); } while (0)
#define TAPB(v) do { EMIT(((v) & 1) ^ 1); RAW(v); } while (0)
#define PAUSE() do { int k_ = (nb & 7) ? 16 - (nb & 7) : 16; while (k_--) EMIT(0); } while (0)
    int blocks = 0;
    while (pos < n){
        if (n - pos < 25 || b[pos] != 0x48 || b[pos + 16] != 0x44) break;
        const uint8_t *hd = b + pos; int sum = 0;
        for (int i = 1; i < 24; i++) sum = (sum + hd[i]) & 255;
        if (hd[24] != sum) break;
        int len = hd[21] | (hd[22] << 8);
        pos += 25;
        while (pos < n && (b[pos] == 10 || b[pos] == 13)) pos++;
        if (pos >= n || b[pos] != 0x44 || n - pos < len + 2) break;
        const uint8_t *pl = b + pos;
        for (int i = 0; i < 800; i++) EMIT(0);
        for (int i = 0; i < 1600; i++) EMIT(1);
        RAW(0x7F);
        for (int i = 0; i < 25; i++) TAPB(hd[i]);
        TAPB(0); PAUSE();
        for (int i = 0; i < 1600; i++) EMIT(1);
        RAW(0x7F);
        for (int i = 0; i < len + 2; i++) TAPB(pl[i]);
        TAPB(0); PAUSE();
        pos += len + 2;
        while (pos < n && (b[pos] == 10 || b[pos] == 13)) pos++;
        blocks++;
    }
#undef EMIT
#undef RAW
#undef TAPB
#undef PAUSE
    if (!blocks){ free(bits); return 0; }
    free(tbits); tbits = bits; tnbits = nb;
    tape_rewind();
    snprintf(g_status, sizeof(g_status), "Kazeta: %d bloku, ceka na motor", blocks);
    return 1;
}

// ---------------- pamet a porty ----------------
static void rebuild_disp(int rows){
    memset(addr_fb, 0, sizeof(addr_fb));
    int fb = 0;
    for (int y = rows; y != 0 && fb < H * 40; y--){
        int low = (y >> 1) | ((y & 1) << 7);
        for (int col = 0; col < 40; col++, fb++) addr_fb[fb] = (0xFF00 - col * 0x100) | low;
    }
}
static int ondra_rd(int a){
    if (iosel && a >= 0xE000) return (io[a & 0xFF] & 0x7F) | (tape_in << 7);
    if (!mp1 && a < 0x4000) return rom[a];
    return mem[a];
}
static void ondra_wr(int a, int v){
    if (iosel && a >= 0xE000) return;
    if (!mp1 && a < 0x4000) return;
    mem[a] = v;
}
static int ondra_in(int port){
    port &= 0xFF;
    // vedlejsi efekt IN A,(C): hodnota pro 8253 = ROL8(C); kanal 0 = pocet obrazovych radku
    if (sel8253 == 0){
        int v = ((port << 1) | (port >> 7)) & 0xFF;
        if (v != nroz){ nroz = v; rebuild_disp(nroz); }
    }
    return 0xFF;
}
static void out03(int v){
    int c = (v >> 3) & 1;
    if (c != cas_out){ cas_out = c; snd_event(); }
    mp1 = (v & 2) != 0; iosel = (v & 4) != 0; sel8253 = (v >> 4) & 3;
    video_en = v & 1;
}
static void ondra_out(int port, int v, int elapsed){
    port &= 0xFF;
    chunk_t = elapsed;
    v &= 0xFF;
    if (!(port & 0x08)) out03(v);
    if (!(port & 0x01)){
        int stb = (v >> 3) & 1;
        port0A = v;
        int motor = (v & 0x10) != 0;
        if (motor != t_motor){ t_motor = motor; tape_transport(); }
        int tn = (v >> 5) & 7;
        if (tn != tone){ tone = tn; snd_event(); }
        if (melodik_stb == 1 && stb == 0){
            psg_write(&psg, port09);
            io[0x0F] &= ~(1 << 5);                          // BUSY = 0 (Melodik pritomen)
            busy_t = CPU_HZ / 1000;                         // ~1 ms
        }
        melodik_stb = stb;
    }
    if (!(port & 0x02)) port09 = v;
    chunk_t = 0;
}

// ---------------- stroj ----------------
static void fill_socket(const unsigned char *d, unsigned n, int off){
    for (int i = 0; i < 0x2000; i++) rom[off + i] = d ? d[i % n] : 0xFF;
}
static void ondra_reset(void){
    memset(mem, 0, sizeof(mem));
    memset(io, 0xFF, sizeof(io));
    port0A = 0xFF; port09 = 0xFF; melodik_stb = 0;
    psg_reset(&psg); busy_t = 0;
    video_en = mp1 = iosel = 0; sel8253 = 0; nroz = 0;
    tone = 0; cas_out = 0; t_motor = 0; snd_packed = 0; nev = 0;
    rebuild_disp(0);
    tape_rewind();
    Z80Reset(&cpu); halted = 0;
}
static void ondra_bus(void){
    zm.rd = ondra_rd; zm.rdop = NULL; zm.wr = ondra_wr; zm.fetch = ondra_rd; zm.in = ondra_in; zm.out = ondra_out; zm.rd_int = NULL; zm_stop = 0;
}
static void apply_bin(void){
    // bloky: 0x01 adresa(2) delka(2) data | 0x02 start(2)
    int pos = 0, start = -1;
    const uint8_t *d = bin_data;
    mp1 = 1;
    while (pos < bin_len){
        int typ = d[pos++];
        if (typ == 1 && pos + 4 <= bin_len){
            int a = d[pos] | (d[pos + 1] << 8), l = d[pos + 2] | (d[pos + 3] << 8); pos += 4;
            if (pos + l > bin_len || a + l > 0x10000) break;
            memcpy(mem + a, d + pos, l); pos += l;
        } else if (typ == 2 && pos + 2 <= bin_len){ start = d[pos] | (d[pos + 1] << 8); break; }
        else break;
    }
    if (start >= 0){ cpu.pc = start; halted = 0; }
    snprintf(g_status, sizeof(g_status), "Program spusten od %04X", start & 0xFFFF);
}
static int ondra_media(const char *path){
    if (!strcmp(path, ":demo")){
        if (!ondra_demo_len){ snprintf(g_status, sizeof(g_status), "Ukazka neni v teto verzi"); return 0; }
        free(bin_data); bin_data = malloc(ondra_demo_len); if (!bin_data) return 0;
        memcpy(bin_data, ondra_demo, ondra_demo_len); bin_len = ondra_demo_len; bin_wait = 100;
        snprintf(g_status, sizeof(g_status), "Program se zavede za 2 s");
        return 1;
    }
    static uint8_t buf[1 << 18];
    int n = cr_load_file(path, buf, sizeof(buf));
    if (n <= 0) return 0;
    size_t l = strlen(path);
    if (l > 4 && !strcasecmp(path + l - 4, ".tap")) return tap_insert(buf, n);
    free(bin_data); bin_data = malloc(n); if (!bin_data) return 0;
    memcpy(bin_data, buf, n); bin_len = n; bin_wait = 100;
    snprintf(g_status, sizeof(g_status), "Program se zavede za 2 s");
    return 1;
}
static void ondra_start(int opt, const char *media){
    g_rom = opt;
    static int inited = 0;
    if (!inited){ psg_init(&psg, 4000000, SND_RATE, 8192); inited = 1; }
    switch (opt){
        case 0: fill_socket(ondra_vili_v27_a, ondra_vili_v27_a_len, 0); fill_socket(ondra_vili_v27_b, ondra_vili_v27_b_len, 0x2000); break;
        case 1: fill_socket(ondra_vili_v25_a, ondra_vili_v25_a_len, 0); fill_socket(ondra_vili_v25_b, ondra_vili_v25_b_len, 0x2000); break;
        case 2: fill_socket(ondra_tesla_v5_a, ondra_tesla_v5_a_len, 0); fill_socket(ondra_tesla_v5_b, ondra_tesla_v5_b_len, 0x2000); break;
        case 3: fill_socket(ondra_basicexp_v5_a, ondra_basicexp_v5_a_len, 0); fill_socket(ondra_basicexp_v5_b, ondra_basicexp_v5_b_len, 0x2000); break;
        default: fill_socket(ondra_plus_a, ondra_plus_a_len, 0); fill_socket(ondra_plus_b, ondra_plus_b_len, 0x2000); break;
    }
    free(tbits); tbits = NULL; tnbits = 0; t_state = T_EMPTY;
    free(bin_data); bin_data = NULL; bin_len = 0; bin_wait = 0;
    g_status[0] = 0;
    ondra_bus();
    ondra_reset();
    if (media) ondra_media(media);
}
static void run_until(int *cycles, int limit){
    while (*cycles < limit){
        int n = limit - *cycles;
        if (t_state == T_PLAYING && n > 64) n = 64;          // vstup z pasky: jemne kroky
        else if (n > 2000) n = 2000;
        int el;
        if (halted) el = n;
        else {
            el = Z80Emulate(&cpu, n, NULL);
            if (cpu.status == Z80_STATUS_HALT) halted = 1;
        }
        if (el < 1) el = 1;
        *cycles += el; frame_t += el;
        tape_advance(el);
        if (busy_t > 0 && (busy_t -= el) <= 0) io[0x0F] |= 1 << 5;
    }
}
static void render(void){
    uint16_t on = 0xFFFF;
    int px = 0;
    if (video_en){
        int total = nroz * 40; if (total > H * 40) total = H * 40;
        for (int fb = 0; fb < total; fb++){
            int b = mem[addr_fb[fb]];
            for (int bit = 7; bit >= 0; bit--) vbuf[px++] = (b >> bit) & 1 ? on : 0;
        }
    }
    while (px < W * H) vbuf[px++] = 0;
}
static void ondra_frame(void){
    if (bin_wait && --bin_wait == 0){ apply_bin(); free(bin_data); bin_data = NULL; }
    if (cpu.iff1){ Z80Interrupt(&cpu, 0xFF, NULL); halted = 0; }
    int cycles = 0;
    frame_t = 0; nev = 0;
    run_until(&cycles, VIDEO_START_T);
    render();
    int target = video_en ? (312 - nroz) * 128 : FRAME_T;
    run_until(&cycles, target);
    if (cycles < FRAME_T){ int rest = FRAME_T - cycles; tape_advance(rest); }   // DMA: paska bezi dal
    snd_frame_len = target > 0 ? target : 1;
}
static const uint16_t *ondra_video(void){ return vbuf; }

// zvuk: multivibrator (hrana -> pulz 0,2 ms, pak volny beh na frekvenci tonu), kazetovy vystup,
// priposlech pasky, Melodik. Jako AudioWorklet v ondra.js.
static void ondra_audio(short *out, int n){
    static const int FREQ[8] = { 0, 384, 606, 827, 1366, 1508, 1615, 1753 };
    static int prev_tone, burst, burst_len, osc_tone, packed_now;
    static uint32_t free_ph;
    static int mix[SND_FRAME * 2];
    const int burst_samples = SND_RATE / 5000;      // 0,2 ms
    const int AMP = 5200;                           // 0,2 z plne skaly
    if (n > SND_FRAME * 2) n = SND_FRAME * 2;
    int e = 0;
    for (int i = 0; i < n; i++){
        long t = (long)i * snd_frame_len / n;
        while (e < nev && ev_t[e] <= t) packed_now = ev_v[e++];
        int tn = (packed_now >> 1) & 7, cas = packed_now & 1, tape = (packed_now >> 4) & 3;
        if (tn != prev_tone){
            if (tn > 0){ burst_len = burst_samples; burst = burst_len; osc_tone = tn; free_ph = 0; }
            else { burst = 0; osc_tone = 0; }
            prev_tone = tn;
        }
        int s = cas ? AMP : -AMP;
        if (tape & 1) s += (tape & 2) ? AMP * 3 / 4 : -AMP * 3 / 4;
        if (burst > 0){
            // pulz = pulvlna sinu: aproximace parabolou 4x(1-x)
            int x = (burst_len - burst) * 1024 / burst_len;      // 0..1024
            s += AMP * 4 * x / 1024 * (1024 - x) / 1024;
            if (--burst == 0) free_ph = 0x80000000u;
        } else if (tn > 0){
            free_ph += (uint32_t)(((uint64_t)FREQ[osc_tone] << 32) / SND_RATE);
            s += (free_ph < 0x80000000u) ? AMP : -AMP;
        }
        mix[i] = s;
    }
    while (e < nev) packed_now = ev_v[e++];
    psg_render_add(&psg, mix, n);
    for (int i = 0; i < n; i++){ int v = mix[i]; out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
}

// ---------------- klavesnice ----------------
// kod = adresa(0..9) << 3 | bit ; joystick (E009) jde pres joy bity
#define KC(a, b) (((a) << 3) | (b))
static const CrKey KEYS[] = {
    {0,0,1,"Q",KC(0,4)},{0,1,1,"W",KC(0,2)},{0,2,1,"E",KC(0,1)},{0,3,1,"R",KC(0,0)},{0,4,1,"T",KC(0,3)},
    {0,5,1,"Y",KC(6,3)},{0,6,1,"U",KC(6,0)},{0,7,1,"I",KC(6,1)},{0,8,1,"O",KC(6,2)},{0,9,1,"P",KC(6,4)},
    {1,0,1,"A",KC(1,4)},{1,1,1,"S",KC(1,2)},{1,2,1,"D",KC(1,1)},{1,3,1,"F",KC(1,0)},{1,4,1,"G",KC(1,3)},
    {1,5,1,"H",KC(5,3)},{1,6,1,"J",KC(5,0)},{1,7,1,"K",KC(5,1)},{1,8,1,"L",KC(5,2)},{1,9,1,"ENT",KC(5,4)},
    {2,0,1,"SHF",KC(4,4),1},{2,1,1,"Z",KC(2,2)},{2,2,1,"X",KC(2,1)},{2,3,1,"C",KC(2,0)},{2,4,1,"V",KC(2,3)},
    {2,5,1,"B",KC(7,3)},{2,6,1,"N",KC(7,0)},{2,7,1,"M",KC(7,1)},{2,8,1,"^",KC(7,2)},{2,9,1,"CTL",KC(7,4),1},
    {3,0,1,"SYM",KC(2,4),1},{3,1,1,"0-9",KC(4,1),1},{3,2,1,"CS",KC(4,2),1},{3,3,4,"SPACE",KC(3,0)},
    {3,7,1,"<",KC(8,1)},{3,8,1,"v",KC(8,2)},{3,9,1,">",KC(8,4)},
};
#define NK ((int)(sizeof(KEYS) / sizeof(KEYS[0])))
static int find_code(int c){ for (int i = 0; i < NK; i++) if (KEYS[i].code == c) return i; return -1; }
static void ondra_keys(const uint8_t *down, int joy){
    for (int a = 0; a < 10; a++) io[a] = 0xFF;
    for (int i = 0; i < NK; i++) if (down[i]) io[KEYS[i].code >> 3] &= ~(1 << (KEYS[i].code & 7));
    // joystick E009: b0 vpravo, b1 vlevo, b2 nahoru, b3 dolu, b4 fire
    if (joy & 1) io[9] &= ~1;
    if (joy & 2) io[9] &= ~2;
    if (joy & 8) io[9] &= ~4;
    if (joy & 4) io[9] &= ~8;
    if (joy & 16) io[9] &= ~16;
}
static int ondra_otg(int code){
    switch (code){
        case KEY_LEFTSHIFT: return find_code(KC(4,4));
        case KEY_RIGHTSHIFT: return find_code(KC(4,4));             // oba Shifty = SHIFT (cislice resi ondra_combo)
        case KEY_LEFTALT: return find_code(KC(2,4));
        case KEY_RIGHTALT: case KEY_CAPSLOCK: return find_code(KC(4,2));
        case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return find_code(KC(7,4));
        case KEY_SPACE: return find_code(KC(3,0));
        case KEY_ENTER: case KEY_KPENTER: return find_code(KC(5,4));
        case KEY_UP: return find_code(KC(7,2));
        case KEY_RIGHT: return find_code(KC(8,4));
        case KEY_DOWN: return find_code(KC(8,2));
        case KEY_LEFT: case KEY_BACKSPACE: return find_code(KC(8,1));
    }
    static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
    char l[2] = { 0, 0 };
    if (code >= KEY_Q && code <= KEY_P) l[0] = row1[code - KEY_Q];
    else if (code >= KEY_A && code <= KEY_L) l[0] = row2[code - KEY_A];
    else if (code >= KEY_Z && code <= KEY_M) l[0] = row3[code - KEY_Z];
    else return -1;
    for (int i = 0; i < NK; i++) if (!strcmp(KEYS[i].lab, l)) return i;
    return -1;
}
// USB/BT klavesnice (US rozlozeni): cislice = NUMBERS (0-9) + horni rada, znaky = SYMBOLS + klavesa
// (vrstvy podle popisku klaves Ondry: Q = ! 1, W = " 2 ... P = @ 0, A = -, S = +, D = =, G = _, H = <, J = >,
//  K = [, L = ], Z = *, X = /, C = :, V = ;, B = ?, N = ,, M = .)
static int ondra_combo(int code, int shift, int *k){
    static const char top[] = "QWERTYUIOP";
    const int NUM = KC(4,1), SYM = KC(2,4);
    char key = 0; int mod = SYM;
    if (code >= KEY_1 && code <= KEY_0){
        int d = code - KEY_1;                                   // 0..9 = klavesy 1..9,0
        if (!shift){ key = top[d]; mod = NUM; }
        else { static const char sh[10] = { 'Q', 'P', 'E', 'R', 'T', 0, 'Y', 'Z', 'I', 'O' };   // ! @ # $ % ^ & * ( )
               key = sh[d]; }
    } else switch (code){
        case KEY_MINUS:      key = shift ? 'G' : 'A'; break;   // _  -
        case KEY_EQUAL:      key = shift ? 'S' : 'D'; break;   // +  =
        case KEY_COMMA:      key = shift ? 'H' : 'N'; break;   // <  ,
        case KEY_DOT:        key = shift ? 'J' : 'M'; break;   // >  .
        case KEY_SLASH:      key = shift ? 'B' : 'X'; break;   // ?  /
        case KEY_SEMICOLON:  key = shift ? 'C' : 'V'; break;   // :  ;
        case KEY_APOSTROPHE: key = shift ? 'W' : 'U'; break;   // "  '
        case KEY_LEFTBRACE:  key = shift ? 0 : 'K'; break;     // [
        case KEY_RIGHTBRACE: key = shift ? 0 : 'L'; break;     // ]
        case KEY_KPMINUS:    key = 'A'; break;
        case KEY_KPPLUS:     key = 'S'; break;
        case KEY_KPASTERISK: key = 'Z'; break;
        case KEY_KPSLASH:    key = 'X'; break;
    }
    if (!key) return 0;
    char l[2] = { key, 0 };
    int ki = -1; for (int i = 0; i < NK; i++) if (!strcmp(KEYS[i].lab, l)) ki = i;
    int mi = find_code(mod);
    if (ki < 0 || mi < 0) return 0;
    k[0] = mi; k[1] = ki; return 2;
}
static const char *ondra_opt_name(int i){
    static const char *N[5] = { "ViLi 2.7", "ViLi 2.5", "Tesla V5", "BASIC EXP V5", "Ondra PLUS" };
    return N[i < 0 || i > 4 ? 0 : i];
}

// ---------------- stav ----------------
struct ondra_state {
    char magic[8]; int rom;
    unsigned char regs[14]; unsigned short alt[4]; int i, r, pc, iff1, iff2, im, halted;
    int port0A, port09, melodik_stb, video_en, mp1, iosel, sel8253, nroz, cas_out, tone;
    int psg_reg[8], psg_latch;
};
static int ondra_save(const char *path){
    FILE *f = fopen(path, "wb"); if (!f) return 0;
    struct ondra_state s; memset(&s, 0, sizeof(s)); memcpy(s.magic, "ONDRAST1", 8);
    s.rom = g_rom;
    memcpy(s.regs, cpu.registers.byte, 14); memcpy(s.alt, cpu.alternates, sizeof(s.alt));
    s.i = cpu.i; s.r = cpu.r; s.pc = cpu.pc; s.iff1 = cpu.iff1; s.iff2 = cpu.iff2; s.im = cpu.im; s.halted = halted;
    s.port0A = port0A; s.port09 = port09; s.melodik_stb = melodik_stb; s.video_en = video_en; s.mp1 = mp1;
    s.iosel = iosel; s.sel8253 = sel8253; s.nroz = nroz; s.cas_out = cas_out; s.tone = tone;
    memcpy(s.psg_reg, psg.reg, sizeof(s.psg_reg)); s.psg_latch = psg.latch;
    int ok = fwrite(&s, sizeof(s), 1, f) == 1 && fwrite(mem, sizeof(mem), 1, f) == 1;
    fclose(f); return ok;
}
static int ondra_load(const char *path){
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    struct ondra_state s; static uint8_t m[0x10000];
    int ok = fread(&s, sizeof(s), 1, f) == 1 && !memcmp(s.magic, "ONDRAST1", 8) && fread(m, sizeof(m), 1, f) == 1;
    fclose(f);
    if (!ok) return 0;
    if (s.rom != g_rom) ondra_start(s.rom, NULL);
    memcpy(mem, m, sizeof(mem));
    memcpy(cpu.registers.byte, s.regs, 14); memcpy(cpu.alternates, s.alt, sizeof(s.alt));
    cpu.i = s.i; cpu.r = s.r; cpu.pc = s.pc; cpu.iff1 = s.iff1; cpu.iff2 = s.iff2; cpu.im = s.im; cpu.status = 0; halted = s.halted;
    port0A = s.port0A; port09 = s.port09; melodik_stb = s.melodik_stb; video_en = s.video_en; mp1 = s.mp1;
    iosel = s.iosel; sel8253 = s.sel8253; nroz = s.nroz; cas_out = s.cas_out; tone = s.tone;
    memcpy(psg.reg, s.psg_reg, sizeof(s.psg_reg)); psg.latch = s.psg_latch;
    rebuild_disp(nroz);
    return 1;
}
static const char *ondra_status(void){
    static char s[48];
    if (t_state == T_PLAYING && tnbits){ snprintf(s, sizeof(s), "Kazeta hraje %d %%", (int)((long)t_half * 100 / (tnbits * 2))); return s; }
    if (t_state == T_DONE) return "Kazeta dohrana";
    return g_status[0] ? g_status : NULL;
}

const Machine m_ondra = {
    .name = "Ondra SPO 186", .id = "ondra", .exts = ".bin.tap",
    .w = W, .h = H,
    .keys = KEYS, .nkeys = NK, .kb_rows = 4, .kb_cols = 10,
    .key_enter = 19, .key_space = 33,
    .otg_key = ondra_otg, .otg_combo = ondra_combo,
    .opt_title = "ROM", .opt_count = 5, .opt_name = ondra_opt_name,
    .start = ondra_start, .reset = ondra_reset, .frame = ondra_frame, .keys_apply = ondra_keys,
    .video = ondra_video, .audio = ondra_audio, .save_state = ondra_save, .load_state = ondra_load,
    .media_insert = ondra_media, .status = ondra_status,
    .help1 = "Cislice: drz 0-9 + horni rada", .help2 = "ViLi: kazetu spustis klavesou",
    .demo = "Ondra mezi balvany",
};
