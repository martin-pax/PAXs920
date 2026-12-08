// radar_hosttest.c - test radaru na PC: web_get pres curl, par snimku, PPM
#include "radar.c"
int web_get(const char *url, const char *outfile, char *err, int errlen){
    char cmd[1024]; snprintf(cmd, sizeof cmd, "curl -s --compressed -m 20 -f -o '%s' '%s'", outfile, url);
    if (system(cmd)){ snprintf(err, errlen, "curl"); return -1; } return 0;
}
static void snap(const char *n){
    FILE *f = fopen(n, "wb"); fprintf(f, "P6 320 240 255\n");
    for (int i = 0; i < 320 * 240; i++){ uint16_t c = g_back[i]; unsigned char rgb[3] = { (c >> 11) << 3, ((c >> 5) & 63) << 2, (c & 31) << 3 }; fwrite(rgb, 1, 3, f); }
    fclose(f); printf("[SNAP] %s\n", n);
}
static int st = 0; static const char *g_out;
int ht_input(int ms){
    char p[256]; st++;
    usleep(ms * 1000);
    if (st == 30){ snprintf(p, sizeof p, "%s/r1.ppm", g_out); snap(p); return K_NEXT; }
    if (st == 32){ snprintf(p, sizeof p, "%s/r2_sel.ppm", g_out); snap(p); return K_OUT; }
    if (st == 80){ snprintf(p, sizeof p, "%s/r3_100km.ppm", g_out); snap(p); return K_OUT; }
    if (st == 130){ snprintf(p, sizeof p, "%s/r4_200km.ppm", g_out); snap(p); return K_EXIT; }
    return K_NONE;
}
int main(int c, char **v){ g_out = c > 1 ? v[1] : "."; radar_main(); return 0; }
