// cr_test.c - test jader na PC: cr_test ondra|pmd85 opt media|- snimku out.ppm [text_k_napsani od_snimku]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "machine.h"
int cr_load_file(const char *path, uint8_t *buf, int max){
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int n = fread(buf, 1, max, f); fclose(f); return n;
}
static int key_for_lab(const Machine *m, const char *l){ for (int i = 0; i < m->nkeys; i++) if (!strcmp(m->keys[i].lab, l)) return i; return -1; }
static int key_for(const Machine *m, char ch){
    char l[4] = { ch, 0 };
    if (ch == '\n') return m->key_enter;
    if (ch == ' ') return m->key_space;
    for (int i = 0; i < m->nkeys; i++) if (!strcmp(m->keys[i].lab, l)) return i;
    return -1;
}
// CR_OTG=1: znaky jako z USB klavesnice (US) -> otg_combo / otg_key stroje (test kombinaci, napr. Ondra)
#include <linux/input.h>
static int otg_keys(const Machine *m, char ch, int *k){
    static const char *n = "1234567890", *s = "!@#$%^&*()";
    static const struct { char c, sc; int code; } P[] = { {'-','_',KEY_MINUS},{'=','+',KEY_EQUAL},{',','<',KEY_COMMA},{'.','>',KEY_DOT},
        {'/','?',KEY_SLASH},{';',':',KEY_SEMICOLON},{'\'','"',KEY_APOSTROPHE},{'[','{',KEY_LEFTBRACE},{']','}',KEY_RIGHTBRACE} };
    int code = 0, sh = 0; const char *p;
    if ((p = strchr(n, ch)) && ch) code = KEY_1 + (int)(p - n);
    else if ((p = strchr(s, ch)) && ch){ code = KEY_1 + (int)(p - s); sh = 1; }
    else for (unsigned i = 0; i < sizeof P / sizeof P[0]; i++){ if (P[i].c == ch) code = P[i].code; if (P[i].sc == ch){ code = P[i].code; sh = 1; } }
    if (!code) return 0;
    if (m->otg_combo){ int r = m->otg_combo(code, sh, k); if (r > 0) return r; }
    int i = m->otg_key(code); if (i < 0) return 0; k[0] = i; return 1;
}
int main(int argc, char **argv){
    const Machine *m = !strcmp(argv[1], "pmd85") ? &m_pmd85 : !strcmp(argv[1], "mato") ? &m_mato : !strcmp(argv[1], "iq151") ? &m_iq151 : !strcmp(argv[1], "tns") ? &m_tns : !strcmp(argv[1], "hc08") ? &m_hc08 : !strcmp(argv[1], "sapi") ? &m_sapi : &m_ondra;
    m->start(atoi(argv[2]), strcmp(argv[3], "-") ? argv[3] : NULL);
    int nf = atoi(argv[4]); const char *txt = argc > 6 ? argv[6] : ""; int from = argc > 7 ? atoi(argv[7]) : 100;
    short snd[SND_FRAME]; long en = 0;
    FILE *wav = getenv("CR_RAW") ? fopen(getenv("CR_RAW"), "wb") : NULL;   // surovy zvuk S16 mono 32 kHz
    for (int f = 0; f < nf; f++){
        uint8_t down[128] = {0};
        static int per = 0; if (!per) per = getenv("CR_SLOW") ? 12 : 6;
        int k = (f - from) / per, ph = (f - from) % per;      // kazdy znak: per/2 snimku drzet, per/2 pustit
        if (f >= from && k < (int)strlen(txt) && ph < per / 2){
            int kk[3], nk = getenv("CR_OTG") ? otg_keys(m, txt[k], kk) : 0;
            if (nk) for (int j = 0; j < nk; j++){ if (j < nk - 1 || nk == 1 || ph >= 2) down[kk[j]] = 1; }   // prerazovac hned, klavesa o 2 snimky pozdeji
            else { int i = key_for(m, txt[k]); if (i >= 0) down[i] = 1; }
        }
        if (f >= from && k < (int)strlen(txt) && getenv("CR_SHIFTUP") && txt[k] >= 'A' && txt[k] <= 'Z'){   // Shift drzeny pres celou skupinu velkych pismen
            int sh = key_for_lab(m, "SHF"); if (sh >= 0) down[sh] = 1; }
        m->keys_apply(down, 0);
        m->frame();
        if (getenv("CR_RT") && f >= atoi(getenv("CR_RT"))) usleep(20000);   // od snimku CR_RT v realnem case (sit)
        m->audio(snd, SND_FRAME);
        for (int i = 0; i < SND_FRAME; i++) en += abs(snd[i]);
        if (wav) fwrite(snd, 2, SND_FRAME, wav);
    }
    if (wav) fclose(wav);
    printf("%s: audio %ld, stav: %s\n", m->name, en, m->status && m->status() ? m->status() : "-");
    FILE *o = fopen(argv[5], "wb"); fprintf(o, "P6\n%d %d\n255\n", m->w, m->h);
    const uint16_t *v = m->video();
    for (int i = 0; i < m->w * m->h; i++){ uint16_t c = v[i]; fputc((c >> 8) & 0xF8, o); fputc((c >> 3) & 0xFC, o); fputc((c << 3) & 0xF8, o); }
    fclose(o); return 0;
}
