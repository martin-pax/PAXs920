// machine.h — rozhrani jednoho emulovaneho pocitace v CS retro 8bit (csretro.so).
// Frontend (cr_main.c) se stara o displej, vstupy, zvuk a menu; stroj (m_*.c) o emulaci.
#ifndef CR_MACHINE_H
#define CR_MACHINE_H
#include <stdint.h>

#define SND_RATE 32000
#define SND_FRAME (SND_RATE / 50)          // 640 vzorku na snimek 50 Hz

// klavesa na dotykove klavesnici: pozice v mrizce + kod pro stroj
typedef struct {
    uint8_t row, col, w;
    char lab[6];
    int code;                               // vyznam urcuje stroj
    uint8_t mod;                            // 1 = prilepi se (SHIFT apod.)
} CrKey;

// joystick bity pro keys_apply: 0 vpravo, 1 vlevo, 2 dolu, 3 nahoru, 4 fire
typedef struct {
    const char *name;                       // v menu
    const char *id;                         // slozka / jmeno souboru (ondra, pmd85)
    const char *exts;                       // pripony medii, napr. ".bin.tap"
    int w, h;                               // velikost obrazu stroje (max 320 x 256)
    // klavesnice na displeji
    const CrKey *keys; int nkeys, kb_rows, kb_cols;
    int key_enter, key_space;               // indexy pro zelenou / zlutou
    int  (*otg_key)(int linux_code);        // USB/BT klavesa -> index v keys (-1 = nic)
    // nepovinne: USB/BT klavesa jako kombinace klaves stroje (Ondra: cislice = 0-9 + horni rada, znaky = SYM + klavesa).
    // shift = drzi se Shift na PC. Vraci pocet indexu v keys[] (max 3), 0 = neni kombinace -> otg_key.
    // Po dobu kombinace frontend pusti Shift stroje (PC Shift+1 = '!' nema byt SHIFT na stroji).
    int  (*otg_combo)(int linux_code, int shift, int *keys);
    // volby v menu stroje (napr. ROM / model): pocet hodnot, jmeno hodnoty
    const char *opt_title;
    int opt_count;
    const char *(*opt_name)(int i);
    // beh
    void (*start)(int opt, const char *media);   // zapnout (opt = vybrana volba, media = soubor nebo NULL)
    void (*reset)(void);
    void (*frame)(void);                    // 1/50 s
    void (*keys_apply)(const uint8_t *down, int joy);
    const uint16_t *(*video)(void);         // w*h RGB565
    void (*audio)(short *out, int n);
    int  (*save_state)(const char *path);
    int  (*load_state)(const char *path);
    int  (*media_insert)(const char *path); // vlozit kazetu/program za behu (1 = OK)
    const char *(*status)(void);            // kratky stav (kazeta apod.) nebo NULL
    const char *help1, *help2;              // napoveda v menu stroje
    const char *demo;                       // vestavena ukazka (medium ":demo"), NULL = zadna
} Machine;

extern const Machine m_ondra, m_pmd85, m_mato, m_iq151, m_tns, m_hc08, m_sapi;

// spolecne
static inline uint16_t cr_rgb(int r, int g, int b){ return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
int cr_load_file(const char *path, uint8_t *buf, int max);   // vraci delku nebo -1

// SN76489 (cr_psg.c)
typedef struct {
    int reg[8], latch, rate;
    uint32_t phase[3];
    uint64_t noise_phase;
    uint32_t lfsr;
    uint32_t clock;
    int gain;                               // amplituda pri utlumu 0 (S16)
} Psg;
void psg_init(Psg *p, uint32_t clock, int rate, int gain);
void psg_reset(Psg *p);
void psg_write(Psg *p, int v);
void psg_render_add(Psg *p, int *mix, int n);   // pricte n vzorku do mix

#endif
