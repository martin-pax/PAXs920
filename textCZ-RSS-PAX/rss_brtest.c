// rss_brtest.c - test prohlizece na PC: pro kazdy feed otevre 1. clanek, snimek 1. obrazovky + po 2 strankach
#define _init rss_init_unused
#include "rssCesky.c"
#undef _init
char web_final_url[1024], web_content_type[128];
void web_resolve(const char *base, const char *loc, char *out, int ol);
static const char *g_out;
int web_get(const char *url, const char *outfile, char *err, int errlen){
    char cmd[2048];
    snprintf(cmd, sizeof cmd, "curl -s --compressed -L -m 20 -A 'Mozilla/5.0 (PAX S920; Linux armv6l) RSSreader/2.0' -o '%s' -D /tmp/rssbr.hdr -w '%%{url_effective}' '%s' > /tmp/rssbr.url", outfile, url);
    if (system(cmd)){ snprintf(err, errlen, "curl"); return -1; }
    FILE *f = fopen("/tmp/rssbr.url", "r"); if (f){ if (!fgets(web_final_url, sizeof web_final_url, f)) web_final_url[0] = 0; fclose(f); }
    web_content_type[0] = 0;
    f = fopen("/tmp/rssbr.hdr", "r"); if (f){ char l[512]; while (fgets(l, sizeof l, f)) if (!strncasecmp(l, "Content-Type:", 13)) snprintf(web_content_type, sizeof web_content_type, "%s", l + 13); fclose(f); }
    return 0;
}
static void snap(const char *name){
    char p[512]; snprintf(p, sizeof p, "%s/%s.ppm", g_out, name);
    FILE *f = fopen(p, "wb"); if (!f) return;
    fprintf(f, "P6 240 320 255\n");
    for (int y = 0; y < 320; y++) for (int x = 0; x < 240; x++){
        unsigned short c = back_get(x, y);
        unsigned char rgb[3] = { (unsigned char)(((c >> 11) & 31) << 3), (unsigned char)(((c >> 5) & 63) << 2), (unsigned char)((c & 31) << 3) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
static int g_n = 0; static char g_name[64];
int ht_input(int t){
    (void)t; g_n++;
    char nm[96];
    if (g_n == 1){ snprintf(nm, sizeof nm, "%s_a", g_name); snap(nm); return IN_PGDN; }
    if (g_n == 2) return IN_PGDN;
    if (g_n == 3){ snprintf(nm, sizeof nm, "%s_b", g_name); snap(nm); return IN_RIGHT; }
    if (g_n == 4) return IN_RIGHT;
    if (g_n == 5){ snprintf(nm, sizeof nm, "%s_c", g_name); snap(nm); return IN_EXIT; }
    return IN_EXIT;
}
int main(int argc, char **argv){
    g_out = argc > 1 ? argv[1] : ".";
    fb_init(); g_cfg = (cfg_t){ 0, 1, 0, 3, 2 };
    for (int i = 0; i < NFEEDS; i++){
        if (!FEEDS[i].url || !strncmp(FEEDS[i].url, "help", 4) || !strncmp(FEEDS[i].url, "settings", 8)) continue;
        char err[64];
        if (web_get(FEEDS[i].url, RSS_FILE, err, sizeof err)) continue;
        parse_rss_titles(RSS_FILE);
        if (!g_item_count || !g_items[0].link[0]){ printf("[T] %s: no link\n", FEEDS[i].name); continue; }
        snprintf(g_name, sizeof g_name, "%02d", i);
        g_n = 0;
        printf("[T] %02d %s -> %s\n", i, FEEDS[i].name, g_items[0].link); fflush(stdout);
        browser_run(g_items[0].link);
    }
    return 0;
}
