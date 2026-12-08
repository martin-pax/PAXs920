// tt_hosttest.c - test teletextu na PC: web_get pres curl, scenar vstupu, snimky
#define _init tt_unused
#include "TELETEXT.c"
#undef _init
int web_get(const char *url, const char *outfile, char *err, int errlen){
    char cmd[1024]; snprintf(cmd, sizeof cmd, "curl -s --compressed -m 15 -f -o '%s' '%s'", outfile, url);
    if (system(cmd)){ snprintf(err, errlen, "curl"); return -1; } return 0;
}
static void snap(const char *n){
    char p[256]; snprintf(p, sizeof p, "%s.ppm", n); FILE *f = fopen(p, "wb");
    fprintf(f, "P6 320 240 255\n");
    for (int i = 0; i < 320 * 240; i++){ uint16_t c = g_back[i]; unsigned char rgb[3] = { (c >> 11) << 3, ((c >> 5) & 63) << 2, (c & 31) << 3 }; fwrite(rgb, 1, 3, f); }
    fclose(f); printf("[SNAP] %s\n", n);
}
static int st = 0;
int ht_input(int t){
    (void)t; st++;
    switch (st){
        case 1: snap("t1_start"); g_digit = 1; return K_DIGIT;
        case 2: g_digit = 0; return K_DIGIT;
        case 3: snap("t2_typing"); g_digit = 1; return K_DIGIT;
        case 4: snap("t3_page101"); g_tap_x = 284; g_tap_y = 46; return T_TAP;   // odkaz "133" vpravo
        case 5: snap("t4_after_tap"); g_digit = 7; return K_DIGIT;
        case 6: g_digit = 6; return K_DIGIT;
        case 7: g_digit = 4; return K_DIGIT;
        case 8: snap("t5_764"); return K_SUBN;
        case 9: snap("t6_764b"); return K_ZOOM;
        case 10: snap("t7_zoom"); return K_EXIT;
    }
    return K_EXIT;
}
int main(void){ tt_main(); return 0; }
