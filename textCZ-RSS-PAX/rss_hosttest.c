// rss_hosttest.c - test RSS ctecky na PC: scenar vstupu, snimky obrazovky (PPM 240x320 na vysku)
// gcc -DRSS_HOSTTEST -o /tmp/rssht rss_hosttest.c && /tmp/rssht sample.xml outdir
#define _init rss_init_unused
#include "rssCesky.c"
#undef _init
static const char *g_sample, *g_out;
int web_get(const char *url, const char *outfile, char *err, int errlen){
    (void)url; (void)err; (void)errlen;
    char cmd[512]; snprintf(cmd, sizeof cmd, "cp '%s' '%s'", g_sample, outfile); return system(cmd);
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
    fclose(f); printf("[SNAP] %s\n", name);
}
// scenar: { ms_od_zacatku_kroku, udalost, tap_x, tap_y, drag, jmeno_snimku_pred_udalosti }
typedef struct { int wait_ms, ev, x, y, drag; const char *snap; } step_t;
static const step_t SC[] = {
    {  300, IN_PGDN,   0, 0, 0, "01_menu" },
    {  300, IN_PGUP,   0, 0, 0, "02_menu_pgdn" },
    {  300, IN_DRAG,   0, 0, -60, NULL },
    {  300, IN_TAP,   60, 24 + 19*2 + 5, 0, "03_menu_dragged" },   // tuk na 3. radek
    { 1000, IN_NONE,   0, 0, 0, "04_read_start" },
    { 3500, IN_NONE,   0, 0, 0, "05_read_scrolled" },
    {  200, IN_SWIPE_R,0, 0, 0, NULL },
    {  300, IN_NONE,   0, 0, 0, "06_read_bigger" },
    {  200, IN_SMALLER,0, 0, 0, NULL },
    {  200, IN_SMALLER,0, 0, 0, NULL },
    {  300, IN_NONE,   0, 0, 0, "07_read_smallest" },
    {  200, IN_OK,     0, 0, 0, NULL },
    {  300, IN_MENU,   0, 0, 0, "08_paused" },
    {  300, IN_UP,     0, 0, 0, NULL },
    {  300, IN_UP,     0, 0, 0, NULL },
    {  300, IN_OK,     0, 0, 0, "09_menu_settings_sel" },        // -> Nastaveni
    {  300, IN_RIGHT,  0, 0, 0, "10_settings" },
    {  300, IN_MENU,   0, 0, 0, "11_settings_mono" },
    {  300, IN_EXIT,   0, 0, 0, NULL },
};
static int g_step = 0; static long g_step_t = 0; static int g_mx_frames = 0;
int ht_input(int timeout_ms){
    static int n = 0;
    if (g_mx_frames == 1){                   // nastaveni: snimek, zmena pisma, snimek, konec
        n++; if (n == 1){ snap("12_settings"); return IN_DOWN; }
        if (n == 2) return IN_RIGHT;
        if (n == 3) return IN_RIGHT;
        if (n == 4){ snap("13_settings_size"); g_tap_x = 200; g_tap_y = 30; return IN_TAP; }
        if (n == 5){ snap("14_settings_mono"); return IN_MENU; }
        return IN_MENU;
    }
    if (g_mx_frames == 2){ n++; if (n == 80){ snap("15_matrix"); return IN_ANY; } usleep(20000); return IN_NONE; }
    long t = now_ms();
    if (!g_step_t) g_step_t = t;
    if (g_step >= (int)(sizeof SC / sizeof SC[0])) return IN_EXIT;
    const step_t *s = &SC[g_step];
    if (t - g_step_t < s->wait_ms){ usleep((timeout_ms < 30 ? timeout_ms : 30) * 1000); return IN_NONE; }
    if (s->snap) snap(s->snap);
    g_step++; g_step_t = now_ms();
    g_tap_x = s->x; g_tap_y = s->y; g_drag_dy = s->drag;
    return s->ev;
}

int main(int argc, char **argv){
    g_sample = argc > 1 ? argv[1] : "sample.xml"; g_out = argc > 2 ? argv[2] : ".";
    if (argc > 3 && !strcmp(argv[3], "extra")){              // nastaveni + matrix
        fb_init(); g_cfg = (cfg_t){ 0, 1, 0, 3, 2 };
        g_mx_frames = 1;
        settings_screen();
        g_mx_frames = 2;
        matrix_run();
        return 0;
    }
    setenv("TZ", "UTC0", 1); tzset();
    fb_init();
    g_cfg = (cfg_t){ 0, 1, 0, 3, 2 };                   // start rolovani 2 s pro test
    // menu -> rss -> ...
    int sel = 3;
    for (;;){
        int r = source_menu(sel); if (r < 0) break; sel = r;
        if (!strcmp(FEEDS[sel].url, FEED_SETTINGS)){ settings_screen(); continue; }
        if (!strcmp(FEEDS[sel].url, FEED_HELP)){ load_help(); if (start_scrolling() == IN_EXIT) break; continue; }
        char err[64]; web_get(FEEDS[sel].url, RSS_FILE, err, sizeof err);
        parse_rss_titles(RSS_FILE);
        if (start_scrolling() == IN_EXIT) break;
    }
    return 0;
}
