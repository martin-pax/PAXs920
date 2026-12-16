// m_mato.c — Mato (Statny majetok Zavadka, 1989) pro CS retro 8bit.
// Prevod webulatoru mato (src/mato.js + web.js, MIT, viz licence/): RAM 32K + ROM 16K (8000-BFFF) +
// videoRAM 16K (C000-FFFF, 288x256, jen bity 0-5), resetove zrcadlo ROM do prvniho fetch nad 8000h,
// 8255 #1 (F4-F7) klavesnice 7x7 + EOL (PB7) + STOP/SHIFT/CNT (PC4-6) + magnetofon (PC0 ven, PC7 dovnitr)
// + bzucak PC1, 8255 #2 (F8-FB) ROM modul PMD 85. CPU = i8080.c se zpomalenim videem (READY jako PMD).
// Kazeta = WAV (PCM 8/16 bit), Schmittuv klopny obvod, automaticky start pri cteni monitoru (MGLD).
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

extern const unsigned char mato_basic[], mato_hry[];
extern const unsigned mato_hry_len;              // 0 = ROM s hrami neni zabudovana

static I8080 cpu;
static uint8_t ram[0x10000], rom[0x4000];
static int boot, opt_rom;
static int pa, pc_latch;
static int m_pb, m_pc;
static uint8_t *module; static int module_len;
static uint8_t keys[8]; static int k_shift, k_cnt, k_stop, k_eol;
static int speaker;
static uint16_t vbuf[W * H];
static char g_status[48];
// kazeta: binarizovane vzorky
static uint8_t *t_smp; static int t_n, t_rate, t_playing, t_ended;
static uint32_t t_start;            // cpu.cycles pri startu prehravani
static int t_offset, t_pos, t_reads;
// zvuk
#define NEV 4096
static int ev_t[NEV], ev_v[NEV], nev;
static uint32_t frame_start;

static int mato_rd(int a){
    if (a >= 0x8000 && a < 0xC000) return rom[a - 0x8000];
    if (boot && a < 0x8000) return rom[a & 0x3FFF];
    return ram[a];
}
static void mato_wr(int a, int v){ if (a < 0x8000 || a >= 0xC000) ram[a] = v; }
static int tape_level(void){
    if (!t_smp || !t_playing) return 1;
    long pos = (long)((uint64_t)(cpu.cycles - t_start) * t_rate / CLOCK_HZ) + t_offset;
    if (pos >= t_n){ t_playing = 0; t_ended = 1; return 1; }
    t_pos = (int)pos;
    return t_smp[pos];
}
static void set_pc(int v){
    pc_latch = v & 0xFF;
    int spk = (v >> 1) & 1;
    if (spk != speaker){
        speaker = spk;
        if (nev < NEV){ ev_t[nev] = cpu.cycles - frame_start; ev_v[nev] = spk; nev++; }
    }
}
static int mato_in(int p){
    switch (p){
        case 0xF4: return pa;
        case 0xF5: {
            int sel = ~pa & 0xFF, r = 0;
            for (int c = 0; c < 8; c++) if (sel & (1 << c)) r |= keys[c];
            if (k_eol) r |= 0x80;
            return ~r & 0xFF;
        }
        case 0xF6: {
            int at = (cpu.pc - 2) & 0xFFFF;
            if (at == 0x8D66 || at == 0x8F49 || at == 0x8F4F) t_reads += 1000;
            else if (at < 0x8000 || at >= 0xC000) t_reads++;
            int v = pc_latch & 0x0F;
            if (!k_stop) v |= 0x10;
            if (!k_shift) v |= 0x20;
            if (!k_cnt) v |= 0x40;
            if (tape_level()) v |= 0x80;
            return v;
        }
        case 0xF8: { if (!module) return 0xFF; int a = m_pb | (m_pc << 8); return a < module_len ? module[a] : 0xFF; }
        case 0xF9: return m_pb;
        case 0xFA: return m_pc;
        default: return 0xFF;
    }
}
static void mato_out(int p, int v){
    switch (p){
        case 0xF4: pa = v; break;
        case 0xF6: set_pc(v); break;
        case 0xF7:
            if (v & 0x80){ pa = 0; set_pc(0); }
            else { int bit = (v >> 1) & 7; set_pc(v & 1 ? pc_latch | (1 << bit) : pc_latch & ~(1 << bit)); }
            break;
        case 0xF9: m_pb = v; break;
        case 0xFA: m_pc = v; break;
        case 0xFB:
            if (v & 0x80){ m_pb = 0; m_pc = 0; }
            else { int bit = (v >> 1) & 7; m_pc = v & 1 ? m_pc | (1 << bit) : m_pc & ~(1 << bit); }
            break;
    }
}

// ---------------- WAV ----------------
static int wav_insert(const uint8_t *b, int n){
    if (n < 44 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) return 0;
    int p = 12, ch = 1, rate = 0, bits = 0, tag = 1;
    while (p + 8 <= n){
        int len = b[p + 4] | (b[p + 5] << 8) | (b[p + 6] << 16) | (b[p + 7] << 24);
        if (!memcmp(b + p, "fmt ", 4) && p + 24 <= n){
            tag = b[p + 8] | (b[p + 9] << 8); ch = b[p + 10] | (b[p + 11] << 8);
            rate = b[p + 12] | (b[p + 13] << 8) | (b[p + 14] << 16) | (b[p + 15] << 24);
            bits = b[p + 22] | (b[p + 23] << 8);
        }
        if (!memcmp(b + p, "data", 4) && rate){
            if (tag != 1 || (bits != 8 && bits != 16) || ch < 1) return 0;
            int bps = bits / 8, frame = bps * ch;
            int avail = n - p - 8; if (len > avail) len = avail;
            int cnt = len / frame;
            if (cnt <= 0) return 0;
            int16_t *pcm = malloc(cnt * sizeof(int16_t));
            uint8_t *out = malloc(cnt);
            if (!pcm || !out){ free(pcm); free(out); return 0; }
            const uint8_t *q = b + p + 8; int peak = 0;
            for (int i = 0; i < cnt; i++, q += frame){
                int v = bits == 8 ? (q[0] - 128) << 8 : (int16_t)(q[0] | (q[1] << 8));
                pcm[i] = v; if (abs(v) > peak) peak = abs(v);
            }
            // odstraneni DC klouzavym prumerem + Schmittuv klopny obvod (jako web.js binarize)
            int hyst = peak * 8 / 100; if (hyst < 655) hyst = 655;
            long mean = 0; int lvl = 0;                 // mean v 1/2048
            for (int i = 0; i < cnt; i++){
                mean += ((long)pcm[i] * 2048 - mean) / 2000;
                int v = pcm[i] - (int)(mean / 2048);
                if (!lvl && v > hyst) lvl = 1; else if (lvl && v < -hyst) lvl = 0;
                out[i] = lvl;
            }
            free(pcm);
            free(t_smp); t_smp = out; t_n = cnt; t_rate = rate;
            t_playing = 0; t_ended = 0; t_offset = 0; t_pos = 0;
            snprintf(g_status, sizeof(g_status), "Kazeta %d s: MGLD cislo", cnt / rate);
            return 1;
        }
        p += 8 + len + (len & 1);
    }
    return 0;
}

// ---------------- stroj ----------------
static void mato_reset(void){
    memset(ram, 0, sizeof(ram));
    static const I80Bus bus = { mato_rd, mato_wr, mato_in, mato_out };
    cpu.bus = &bus; cpu.video_wait = 1; i80_reset(&cpu);
    boot = 1; pa = 0; pc_latch = 0; m_pb = m_pc = 0; speaker = 0;
    memset(keys, 0, sizeof(keys)); k_shift = k_cnt = k_stop = k_eol = 0;
    if (t_smp){ t_playing = 0; t_ended = 0; t_offset = 0; t_pos = 0; }
}
static int mato_media(const char *path){
    static uint8_t buf[1 << 23];                 // WAV az 8 MB
    int n = cr_load_file(path, buf, sizeof(buf));
    if (n <= 0) return 0;
    size_t l = strlen(path);
    if (l > 4 && !strcasecmp(path + l - 4, ".wav")) return wav_insert(buf, n);
    if (n == 0x4000 && l > 4 && !strcasecmp(path + l - 4, ".rom")){ memcpy(rom, buf, 0x4000); mato_reset(); snprintf(g_status, sizeof(g_status), "Vlastni ROM"); return 1; }
    uint8_t *m = malloc(n); if (!m) return 0;
    memcpy(m, buf, n); free(module); module = m; module_len = n;
    snprintf(g_status, sizeof(g_status), "Modul %d B: spust JOB", n);
    return 1;
}
static void mato_start(int opt, const char *media){
    opt_rom = opt;
    memcpy(rom, (opt == 1 && mato_hry_len) ? mato_hry : mato_basic, 0x4000);
    free(module); module = NULL; module_len = 0;
    free(t_smp); t_smp = NULL; t_n = 0;
    g_status[0] = 0;
    mato_reset();
    if (media) mato_media(media);
}
static void mato_frame(void){
    frame_start = cpu.cycles; nev = 0; t_reads = 0;
    uint32_t end = cpu.cycles + FRAME_CYCLES;
    if (boot){
        while ((int32_t)(cpu.cycles - end) < 0){ i80_step(&cpu); if (cpu.pc >= 0x8000){ boot = 0; break; } }
    }
    while ((int32_t)(cpu.cycles - end) < 0) i80_step(&cpu);
    // automaticky magnetofon: monitor cte pasku -> pustit (od mista, kde se zastavil)
    if (t_smp && !t_playing && !t_ended && t_reads >= 300){ t_playing = 1; t_start = cpu.cycles; t_offset = t_pos; }
    uint16_t *o = vbuf;
    for (int y = 0; y < H; y++){
        const uint8_t *s = ram + 0xC000 + y * 64;
        for (int i = 0; i < 48; i++){
            int b = s[i];
            for (int bit = 1; bit < 0x40; bit <<= 1) *o++ = (b & bit) ? 0xFFFF : 0;
        }
    }
}
static const uint16_t *mato_video(void){ return vbuf; }
static void mato_audio(short *out, int n){
    static int level, hp_x, hp_y;
    int e = 0;
    for (int i = 0; i < n; i++){
        long t = (long)i * FRAME_CYCLES / n;
        while (e < nev && ev_t[e] <= t) level = ev_v[e++];
        int x = level ? 6000 : -6000;
        hp_y = x - hp_x + hp_y * 250 / 256;     // odstraneni DC (bzucak drzeny v 1 = ticho)
        hp_x = x;
        out[i] = hp_y;
    }
    while (e < nev) level = ev_v[e++];
}

// ---------------- klavesnice ----------------
// kod = sloupec << 8 | bit radku; 0x1000 SHIFT, 0x2000 CNT, 0x4000 STOP, 0x8000 EOL
#define MK(c, r) (((c) << 8) | (r))
static const CrKey KEYS[] = {
    {0,0,1,"1",MK(0,1)},{0,1,1,"2",MK(0,2)},{0,2,1,"3",MK(0,4)},{0,3,1,"4",MK(0,8)},{0,4,1,"5",MK(0,16)},{0,5,1,"6",MK(0,32)},
    {0,6,1,"7",MK(0,64)},{0,7,1,"8",MK(4,8)},{0,8,1,"9",MK(5,8)},{0,9,1,"0",MK(4,2)},{0,10,1,"-",MK(4,1)},{0,11,1,"\\",MK(4,4)},
    {1,0,1,"Q",MK(1,1)},{1,1,1,"W",MK(1,2)},{1,2,1,"E",MK(1,4)},{1,3,1,"R",MK(1,8)},{1,4,1,"T",MK(1,16)},{1,5,1,"Z",MK(1,32)},
    {1,6,1,"U",MK(1,64)},{1,7,1,"I",MK(4,64)},{1,8,1,"O",MK(5,64)},{1,9,1,"P",MK(5,1)},{1,10,1,"@",MK(6,8)},{1,11,1,"<",MK(6,16)},
    {2,0,1,"A",MK(2,1)},{2,1,1,"S",MK(2,2)},{2,2,1,"D",MK(2,4)},{2,3,1,"F",MK(2,8)},{2,4,1,"G",MK(2,16)},{2,5,1,"H",MK(2,32)},
    {2,6,1,"J",MK(2,64)},{2,7,1,"K",MK(4,32)},{2,8,1,"L",MK(5,32)},{2,9,1,";",MK(5,4)},{2,10,1,":",MK(6,64)},{2,11,1,">",MK(6,32)},
    {3,0,1,"Y",MK(3,1)},{3,1,1,"X",MK(3,2)},{3,2,1,"C",MK(3,4)},{3,3,1,"V",MK(3,8)},{3,4,1,"B",MK(3,16)},{3,5,1,"N",MK(3,32)},
    {3,6,1,"M",MK(3,64)},{3,7,1,",",MK(4,16)},{3,8,1,".",MK(5,16)},{3,9,1,"/",MK(5,2)},{3,10,1,"^",MK(6,2)},{3,11,1,"v",MK(6,1)},
    {4,0,2,"SHF",0x1000,1},{4,2,2,"CNT",0x2000,1},{4,4,4,"SPACE",MK(6,4)},{4,8,2,"EOL",0x8000},{4,10,2,"STP",0x4000},
};
#define NK ((int)(sizeof(KEYS) / sizeof(KEYS[0])))
static int find_code(int c){ for (int i = 0; i < NK; i++) if (KEYS[i].code == c) return i; return -1; }
static void mato_keys(const uint8_t *down, int joy){
    memset(keys, 0, sizeof(keys)); k_shift = k_cnt = k_stop = k_eol = 0;
    for (int i = 0; i < NK; i++) if (down[i]){
        int c = KEYS[i].code;
        if (c == 0x1000) k_shift = 1;
        else if (c == 0x2000) k_cnt = 1;
        else if (c == 0x4000) k_stop = 1;
        else if (c == 0x8000) k_eol = 1;
        else keys[c >> 8] |= c & 0xFF;
    }
    // PIN pad: smery = sipky Mata, fire = mezera
    if (joy & 1) keys[6] |= 32;
    if (joy & 2) keys[6] |= 16;
    if (joy & 4) keys[6] |= 1;
    if (joy & 8) keys[6] |= 2;
    if (joy & 16) keys[6] |= 4;
}
static int mato_otg(int code){
    switch (code){
        case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return find_code(0x1000);
        case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return find_code(0x2000);
        case KEY_ESC: return find_code(0x4000);
        case KEY_ENTER: case KEY_KPENTER: return find_code(0x8000);
        case KEY_SPACE: return find_code(MK(6,4));
        case KEY_LEFT: case KEY_BACKSPACE: return find_code(MK(6,16));
        case KEY_RIGHT: return find_code(MK(6,32));
        case KEY_UP: return find_code(MK(6,2));
        case KEY_DOWN: return find_code(MK(6,1));
        case KEY_MINUS: return find_code(MK(4,1));
        case KEY_BACKSLASH: return find_code(MK(4,4));
        case KEY_LEFTBRACE: return find_code(MK(6,8));
        case KEY_SEMICOLON: return find_code(MK(5,4));
        case KEY_APOSTROPHE: return find_code(MK(6,64));
        case KEY_COMMA: return find_code(MK(4,16));
        case KEY_DOT: return find_code(MK(5,16));
        case KEY_SLASH: return find_code(MK(5,2));
        case KEY_Y: return find_code(MK(1,32));        // QWERTZ podle polohy
        case KEY_Z: return find_code(MK(3,1));
    }
    static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
    char l[2] = { 0, 0 };
    if (code >= KEY_1 && code <= KEY_9) l[0] = '1' + code - KEY_1;
    else if (code == KEY_0) l[0] = '0';
    else if (code >= KEY_Q && code <= KEY_P) l[0] = row1[code - KEY_Q];
    else if (code >= KEY_A && code <= KEY_L) l[0] = row2[code - KEY_A];
    else if (code >= KEY_Z && code <= KEY_M) l[0] = row3[code - KEY_Z];
    else return -1;
    for (int i = 0; i < NK; i++) if (!strcmp(KEYS[i].lab, l)) return i;
    return -1;
}
static const char *mato_opt_name(int i){ return i == 1 ? "Monitor + hry" : "BASIC-G + DEMO"; }

// ---------------- stav ----------------
struct mato_state { char magic[8]; int opt; I8080 cpu; int boot, pa, pc_latch, m_pb, m_pc, speaker; };
static int mato_save(const char *path){
    FILE *f = fopen(path, "wb"); if (!f) return 0;
    struct mato_state s; memset(&s, 0, sizeof(s)); memcpy(s.magic, "MATOST01", 8);
    s.opt = opt_rom; s.cpu = cpu; s.boot = boot; s.pa = pa; s.pc_latch = pc_latch; s.m_pb = m_pb; s.m_pc = m_pc; s.speaker = speaker;
    int ok = fwrite(&s, sizeof(s), 1, f) == 1 && fwrite(ram, sizeof(ram), 1, f) == 1;
    fclose(f); return ok;
}
static int mato_load(const char *path){
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    struct mato_state s; static uint8_t r[0x10000];
    int ok = fread(&s, sizeof(s), 1, f) == 1 && !memcmp(s.magic, "MATOST01", 8) && fread(r, sizeof(r), 1, f) == 1;
    fclose(f);
    if (!ok) return 0;
    if (s.opt != opt_rom) mato_start(s.opt, NULL);
    memcpy(ram, r, sizeof(ram));
    { const I80Bus *b = cpu.bus; cpu = s.cpu; cpu.bus = b; }
    boot = s.boot; pa = s.pa; pc_latch = s.pc_latch; m_pb = s.m_pb; m_pc = s.m_pc; speaker = s.speaker;
    return 1;
}
static const char *mato_status(void){
    static char s[48];
    if (t_smp && t_playing){ snprintf(s, sizeof(s), "Kazeta %d / %d s", t_pos / t_rate, t_n / t_rate); return s; }
    if (t_ended) return "Kazeta dohrana";
    return g_status[0] ? g_status : NULL;
}

const Machine m_mato = {
    .name = "Mato", .id = "mato", .exts = ".wav.rmm.rom.bin",
    .w = W, .h = H,
    .keys = KEYS, .nkeys = NK, .kb_rows = 5, .kb_cols = 12,
    .key_enter = 51, .key_space = 50,
    .otg_key = mato_otg,
    .opt_title = "ROM", .opt_count = 2, .opt_name = mato_opt_name,
    .start = mato_start, .reset = mato_reset, .frame = mato_frame, .keys_apply = mato_keys,
    .video = mato_video, .audio = mato_audio, .save_state = mato_save, .load_state = mato_load,
    .media_insert = mato_media, .status = mato_status,
    .help1 = "Kazeta WAV: MGLD cislo", .help2 = "Modul: JOB  STOP = Esc",
};
