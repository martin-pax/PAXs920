// rss_ui.inc - zobrazeni a ovladani RSS ctecky (vlozeno na konec rssCesky.c)
//
// Displej na vysku 240x320 (logicke souradnice), zalozni buffer -> /dev/fb (320x240, ROT270).
// Pismo: rssfonts.h (DejaVu, ISO-8859-2, 2 bity na pixel), proporcionalni nebo pevna sirka.
// Vstupy: keypad PAXu, USB klavesnice, dotyk (tuk, tah nahoru/dolu, svih doleva/doprava).
#include "rssfonts.h"

#define SCR_W 240
#define SCR_H 320
#define STATUS_H 15
#define MARGIN_X 4
#define VIEW_Y0 2
#define VIEW_Y1 (SCR_H - STATUS_H)
#define MAX_ROWS 2500
#define ROW_CHARS 120

// ---------------- nastaveni (ulozene v /data/app/MAINAPP/rss.cfg) ----------------
#define CFG_PATH "/data/app/MAINAPP/rss.cfg"
static const int SPEED_PX[] = { 6, 10, 14, 20, 30, 45 };       // px za sekundu
#define NSPEED 6
static const int DELAY_S[] = { 2, 4, 6, 10, 15, 20, 30 };
#define NDELAY 7
static const int MATRIX_S[] = { 0, 60, 120, 300 };             // 0 = vypnuto
#define NMATRIX 4
typedef struct { int family, size, delay, speed, matrix; } cfg_t;
static cfg_t g_cfg = { 0, 1, 3, 2, 2 };                         // prop 12, 10 s, 14 px/s, 2 min

static void cfg_clamp(void){
    if (g_cfg.family < 0 || g_cfg.family > 1) g_cfg.family = 0;
    if (g_cfg.size < 0) g_cfg.size = 0;
    if (g_cfg.size >= RF_NSIZES) g_cfg.size = RF_NSIZES - 1;
    if (g_cfg.delay < 0 || g_cfg.delay >= NDELAY) g_cfg.delay = 3;
    if (g_cfg.speed < 0 || g_cfg.speed >= NSPEED) g_cfg.speed = 2;
    if (g_cfg.matrix < 0 || g_cfg.matrix >= NMATRIX) g_cfg.matrix = 2;
}
static void cfg_load(void){
    FILE *f = fopen(CFG_PATH, "r");
    if (f){ if (fscanf(f, "%d %d %d %d %d", &g_cfg.family, &g_cfg.size, &g_cfg.delay, &g_cfg.speed, &g_cfg.matrix) != 5) {} fclose(f); }
    cfg_clamp();
}
static void cfg_save(void){
    FILE *f = fopen(CFG_PATH, "w");
    if (f){ fprintf(f, "%d %d %d %d %d\n", g_cfg.family, g_cfg.size, g_cfg.delay, g_cfg.speed, g_cfg.matrix); fclose(f); }
}
static const rf_font_t *font_cur(void){ return &RF_FONTS[g_cfg.family][g_cfg.size]; }
static const rf_font_t *font_ui(void){ return &RF_FONTS[0][1]; }       // menu: prop 12
static const rf_font_t *font_small(void){ return &RF_FONTS[0][0]; }    // stavovy radek: prop 10

// ---------------- kresleni ----------------
static unsigned short g_back[SCREEN_WIDTH * SCREEN_HEIGHT];
static int g_clip0 = 0, g_clip1 = SCR_H;               // svisly orez (plynule rolovani)

static inline void back_pixel(int x, int y, unsigned short c){
    if (x < 0 || x >= SCR_W || y < g_clip0 || y >= g_clip1) return;
    g_back[x * SCREEN_WIDTH + (SCREEN_WIDTH - 1 - y)] = c;
}
static inline unsigned short back_get(int x, int y){ return g_back[x * SCREEN_WIDTH + (SCREEN_WIDTH - 1 - y)]; }
static inline void back_blend(int x, int y, unsigned short c, int a){     // a = 1..3
    if (x < 0 || x >= SCR_W || y < g_clip0 || y >= g_clip1) return;
    unsigned short *p = &g_back[x * SCREEN_WIDTH + (SCREEN_WIDTH - 1 - y)];
    if (a >= 3){ *p = c; return; }
    unsigned short b = *p;
    int r = (((c >> 11) & 31) * a + ((b >> 11) & 31) * (3 - a)) / 3;
    int g = (((c >> 5) & 63) * a + ((b >> 5) & 63) * (3 - a)) / 3;
    int bl = ((c & 31) * a + (b & 31) * (3 - a)) / 3;
    *p = (unsigned short)((r << 11) | (g << 5) | bl);
}
static void back_fill(int x0, int y0, int w, int h, unsigned short c){
    for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) back_pixel(x, y, c);
}
static void back_flush(void){ if (fb_ptr) memcpy(fb_ptr, g_back, sizeof(g_back)); }

static inline int glyph_idx(unsigned char c){ return c < 32 ? 0 : c - 32; }
static int text_w(const rf_font_t *f, const char *s){
    int w = 0; for (; *s; s++) w += f->g[glyph_idx((unsigned char)*s)].w; return w;
}
static int draw_text(const rf_font_t *f, const char *s, int x, int y, unsigned short color){
    if (y >= g_clip1 || y + f->h <= g_clip0) { return x + text_w(f, s); }
    for (; *s; s++){
        const rf_glyph_t *g = &f->g[glyph_idx((unsigned char)*s)];
        const uint8_t *b = f->bits + g->off;
        int n = 0;
        for (int yy = 0; yy < f->h; yy++)
            for (int xx = 0; xx < g->w; xx++, n++){
                int a = (b[n >> 2] >> ((n & 3) * 2)) & 3;
                if (a) back_blend(x + xx, y + yy, color, a);
            }
        x += g->w;
        if (x >= SCR_W) break;
    }
    return x;
}

static void draw_status(const char *right, unsigned short rcolor){
    int sy = SCR_H - STATUS_H;
    int c0 = g_clip0, c1 = g_clip1; g_clip0 = 0; g_clip1 = SCR_H;
    back_fill(0, sy, SCR_W, STATUS_H, 0);
    back_fill(0, sy, SCR_W, 1, COLOR_DGRAY);
    time_t now = time(NULL); struct tm tmv; localtime_r(&now, &tmv);
    char clk[8]; snprintf(clk, sizeof clk, "%02d:%02d", tmv.tm_hour, tmv.tm_min);
    const rf_font_t *f = font_small();
    draw_text(f, clk, MARGIN_X, sy + 2, COLOR_CYAN);
    draw_text(f, right, SCR_W - MARGIN_X - text_w(f, right), sy + 2, rcolor);
    g_clip0 = c0; g_clip1 = c1;
}

static void show_message(const char *l1, const char *l2, unsigned short color){
    memset(g_back, 0, sizeof g_back);
    g_clip0 = 0; g_clip1 = SCR_H;
    draw_text(font_ui(), l1, MARGIN_X, 130, COLOR_YELLOW);
    if (l2) draw_text(font_ui(), l2, MARGIN_X, 152, color);
    draw_status("", 0);
    back_flush();
}

// ---------------- vstupy: keypad + USB klavesnice + dotyk ----------------
#define PAD_SC_1 2
#define PAD_SC_2 3
#define PAD_SC_3 4
#define PAD_SC_4 5
#define PAD_SC_5 6
#define PAD_SC_6 7
#define PAD_SC_7 8
#define PAD_SC_8 9
#define PAD_SC_9 10
#define PAD_SC_0 11
#define PAD_SC_ENTER 28
#define PAD_SC_ESC 223

enum { IN_NONE, IN_UP, IN_DOWN, IN_PGUP, IN_PGDN, IN_OK, IN_MENU, IN_EXIT,
       IN_LEFT, IN_RIGHT,                   // 4/6: v nastaveni zmena hodnoty
       IN_SMALLER, IN_BIGGER,               // 3/9 pri cteni: velikost pisma
       IN_TAP, IN_DRAG, IN_SWIPE_L, IN_SWIPE_R, IN_ANY,
       IN_OPEN };                           // zeleny ENTER: otevrit (clanek / odkaz)

static int map_key(int code){
    switch (code){
        case PAD_SC_2: case KEY_UP:       return IN_UP;
        case PAD_SC_8: case KEY_DOWN:     return IN_DOWN;
        case PAD_SC_1: case KEY_PAGEUP:  return IN_PGUP;   // 1 / PgUp
        case PAD_SC_7: case KEY_PAGEDOWN: return IN_PGDN;                       // 7 / PgDn
        case PAD_SC_4: case KEY_LEFT:     return IN_LEFT;
        case PAD_SC_6: case KEY_RIGHT:    return IN_RIGHT;
        case PAD_SC_3: case KEY_MINUS: case KEY_KPMINUS: return IN_SMALLER;
        case PAD_SC_9: case KEY_EQUAL: case KEY_KPPLUS:  return IN_BIGGER;
        case PAD_SC_5: case KEY_SPACE: return IN_OK;
        case PAD_SC_ENTER: case KEY_KPENTER: return IN_OPEN;            // KEY_ENTER == PAD_SC_ENTER (28)
        case PAD_SC_0: case KEY_BACKSPACE: case KEY_M:    return IN_MENU;
        case PAD_SC_ESC: case KEY_Q: case KEY_ESC:        return IN_EXIT;
    }
    return IN_NONE;
}

#define MAX_IN 10
static int g_infd[MAX_IN], g_nin = 0;
static void dev_resolve(const char *link, char *out, size_t out_size){
    char t[64]; int n = readlink(link, t, sizeof t - 1);
    if (n <= 0){ out[0] = 0; return; }
    t[n] = 0;
    if (t[0] == '/') snprintf(out, out_size, "%s", t); else snprintf(out, out_size, "/dev/%s", t);
}
static void input_open_all(void){
    char kp[64]; dev_resolve("/dev/keypad", kp, sizeof kp);
    int k = open("/dev/keypad", O_RDONLY | O_NONBLOCK);
    if (k >= 0) g_infd[g_nin++] = k;
    int t = open("/dev/tp", O_RDONLY | O_NONBLOCK);              // dotyk
    char tp[64]; dev_resolve("/dev/tp", tp, sizeof tp);
    if (t >= 0) g_infd[g_nin++] = t;
    for (int n = 0; n < 8 && g_nin < MAX_IN; n++){                // USB klavesnice
        char p[32]; snprintf(p, sizeof p, "/dev/input/event%d", n);
        if (!strcmp(p, kp) || !strcmp(p, tp)) continue;
        if (k >= 0 && !kp[0] && n < 4) continue;
        int fd = open(p, O_RDONLY | O_NONBLOCK);
        if (fd >= 0) g_infd[g_nin++] = fd;
    }
    printf("[INFO] vstupnich zarizeni: %d (tp %s)\n", g_nin, t >= 0 ? "ano" : "ne"); FL();
}
static void input_close_all(void){ for (int i = 0; i < g_nin; i++) close(g_infd[i]); g_nin = 0; }
static void input_drain(void){
    struct input_event ev;
    for (int i = 0; i < g_nin; i++) while (read(g_infd[i], &ev, sizeof ev) == sizeof ev) ;
}

static long now_ms(void){
    struct timeval tv; gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000L + tv.tv_usec / 1000;
}

// dotyk: surove souradnice = body framebufferu (320x240) -> logicke na vysku
static int g_traw_x, g_traw_y, g_tdown, g_tprev;
static int g_tsx, g_tsy, g_tlx, g_tly, g_tmoved; static long g_tst;
int g_tap_x, g_tap_y, g_drag_dy;
static int touch_sync(void){
    int lx = g_traw_y, ly = SCR_H - 1 - g_traw_x;
    int r = IN_NONE;
    if (g_tdown && !g_tprev){ g_tsx = g_tlx = lx; g_tsy = g_tly = ly; g_tst = now_ms(); g_tmoved = 0; }
    else if (g_tdown){
        int dx = lx - g_tsx, dy = ly - g_tsy;
        if (!g_tmoved && (abs(dy) > 10 || abs(dx) > 10)) g_tmoved = abs(dy) >= abs(dx) ? 1 : 2;   // 1 svisle, 2 vodorovne
        if (g_tmoved == 1 && ly != g_tly){ g_drag_dy += ly - g_tly; r = IN_DRAG; }
        g_tlx = lx; g_tly = ly;
    } else if (g_tprev){
        int dx = g_tlx - g_tsx, dy = g_tly - g_tsy;
        if (!g_tmoved && now_ms() - g_tst < 700){ g_tap_x = g_tsx; g_tap_y = g_tsy; r = IN_TAP; }
        else if (g_tmoved == 2 && abs(dx) > 40 && abs(dx) > 2 * abs(dy)) r = dx < 0 ? IN_SWIPE_L : IN_SWIPE_R;
    }
    g_tprev = g_tdown;
    return r;
}

// ceka max timeout_ms na udalost; vraci IN_*
#ifdef RSS_HOSTTEST
int ht_input(int timeout_ms);                  // test na PC: scenar udalosti + snimky obrazovky
#endif
static int input_wait(int timeout_ms){
#ifdef RSS_HOSTTEST
    return ht_input(timeout_ms);
#endif
    struct pollfd pfd[MAX_IN];
    for (int i = 0; i < g_nin; i++){ pfd[i].fd = g_infd[i]; pfd[i].events = POLLIN; pfd[i].revents = 0; }
    if (g_nin == 0){ usleep(timeout_ms * 1000); return IN_NONE; }
    if (poll(pfd, g_nin, timeout_ms) <= 0) return IN_NONE;
    int res = IN_NONE;
    for (int i = 0; i < g_nin; i++){
        if (!(pfd[i].revents & POLLIN)) continue;
        struct input_event ev;
        while (read(pfd[i].fd, &ev, sizeof ev) == sizeof ev){
            int m = IN_NONE;
            if (ev.type == EV_ABS){
                if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) g_traw_x = ev.value;
                if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) g_traw_y = ev.value;
                continue;
            }
            if (ev.type == EV_KEY && ev.code == BTN_TOUCH){ g_tdown = ev.value ? 1 : 0; continue; }
            if (ev.type == EV_SYN && ev.code == SYN_REPORT){ m = touch_sync(); }
            else if (ev.type == EV_KEY && ev.value){
                m = map_key(ev.code);
                if (ev.value == 2 && m != IN_UP && m != IN_DOWN && m != IN_PGUP && m != IN_PGDN) m = IN_NONE;
                if (m == IN_NONE && ev.value == 1) m = IN_ANY;     // jina klavesa (screensaver)
            }
            if (m != IN_NONE && (res == IN_NONE || res == IN_DRAG || res == IN_ANY)) res = m;
        }
    }
    return res;
}

// ---------------- menu zdroju ----------------
#define MENU_Y0 24
static int menu_rh(void){ return font_ui()->h + 4; }
static int menu_rows(void){ return (SCR_H - MENU_Y0 - STATUS_H - 2) / menu_rh(); }
static int menu_step(int sel, int dir){
    for (int k = 0; k < NFEEDS; k++){ sel = (sel + dir + NFEEDS) % NFEEDS; if (FEEDS[sel].url) return sel; }
    return sel;
}
static int source_menu(int sel)
{
    static int first = 0;
    int drag_acc = 0;
    input_drain();
    for (;;){
        int rows = menu_rows(), rh = menu_rh();
        if (sel < first) first = sel;
        if (sel >= first + rows) first = sel - rows + 1;
        if (first > 0 && !FEEDS[first - 1].url && sel == first) first--;
        if (first > NFEEDS - rows) first = NFEEDS - rows > 0 ? NFEEDS - rows : 0;
        if (first < 0) first = 0;

        memset(g_back, 0, sizeof g_back); g_clip0 = 0; g_clip1 = SCR_H;
        draw_text(font_ui(), "RSS \xe8te\xe8ka / RSS reader", MARGIN_X, 3, COLOR_RED);   // "ctecka" s hacky (ISO-8859-2)
        back_fill(0, 20, SCR_W, 1, COLOR_DGRAY);
        for (int r = 0; r < rows && first + r < NFEEDS; r++){
            int i = first + r, y = MENU_Y0 + r * rh;
            if (!FEEDS[i].url){ draw_text(font_ui(), FEEDS[i].name, MARGIN_X, y + 2, COLOR_CYAN); continue; }
            if (i == sel) back_fill(0, y, SCR_W - 4, rh - 1, COLOR_SEL_BG);
            draw_text(font_ui(), FEEDS[i].name, MARGIN_X + 10, y + 2, i == sel ? COLOR_YELLOW : COLOR_WHITE);
            if (i == sel) draw_text(font_ui(), ">", MARGIN_X, y + 2, COLOR_YELLOW);
        }
        if (NFEEDS > rows){
            int h = rows * rh, bh = h * rows / NFEEDS, by = MENU_Y0 + h * first / NFEEDS;
            back_fill(SCR_W - 3, MENU_Y0, 3, h, 0x2104);
            back_fill(SCR_W - 3, by, 3, bh, COLOR_GRAY);
        }
        draw_status("2/8 1/7 str. 5=OK 0=konec", COLOR_GREEN);
        back_flush();

        int in = input_wait(1000);
        switch (in){
            case IN_UP:   sel = menu_step(sel, -1); break;
            case IN_DOWN: sel = menu_step(sel, +1); break;
            case IN_PGUP: case IN_LEFT:  for (int k = 0; k < rows - 1; k++){ int n = menu_step(sel, -1); if (n > sel) break; sel = n; } break;
            case IN_PGDN: case IN_RIGHT: for (int k = 0; k < rows - 1; k++){ int n = menu_step(sel, +1); if (n < sel) break; sel = n; } break;
            case IN_OK: case IN_OPEN: return sel;
            case IN_EXIT: case IN_MENU: return -1;
            case IN_TAP: {
                int r = (g_tap_y - MENU_Y0) / rh;
                if (g_tap_y >= MENU_Y0 && r >= 0 && r < rows && first + r < NFEEDS && FEEDS[first + r].url) return first + r;
                if (g_tap_y >= SCR_H - STATUS_H) return -1;              // tuk na stavovy radek = konec
                break;
            }
            case IN_DRAG: {                                              // tah prstem = posun seznamu
                drag_acc += g_drag_dy; g_drag_dy = 0;
                while (drag_acc >= rh && first > 0){ first--; drag_acc -= rh; }
                while (drag_acc <= -rh && first < NFEEDS - rows){ first++; drag_acc += rh; }
                if (sel < first) sel = menu_step(first, +1) ;
                if (sel >= first + rows) sel = menu_step(first + rows, -1);
                if (!FEEDS[sel].url) sel = menu_step(sel, +1);
                // vyber drzet ve viditelne casti, aby se seznam nevracel
                if (sel < first || sel >= first + rows){ for (int i = first; i < first + rows && i < NFEEDS; i++) if (FEEDS[i].url){ sel = i; break; } }
                continue;
            }
        }
        drag_acc = 0;
    }
}

// ---------------- navod ----------------
static void load_help(void){
    static const char *H[][2] = {
        { "RSS READER - HOW TO USE",
          "Reads news from the internet (RSS feeds) and shows them on the PAX screen. "
          "Feeds are downloaded directly over HTTPS (Wi-Fi must be connected); a proxy is used only as a fallback." },
        { "SOURCE MENU",
          "2 / 8 (arrows): move. 1 / 7 (PgUp / PgDn, also 4 / 6): one page. 5 or green ENTER: open. "
          "Touch: tap a source to open it, drag up / down to scroll the list. 0 or red X: back to the clock." },
        { "READING",
          "Headlines are yellow, summaries white. After a short delay the text scrolls smoothly by itself; "
          "at the end it waits and starts again from the top." },
        { "KEYS WHILE READING",
          "2 / 8: one line. 1 / 7 or 4 / 6: one page (auto-scroll then waits 8 s). "
          "3 / 9: smaller / bigger font. 5 or ENTER: pause / continue. 0: source menu. Red X: exit." },
        { "TOUCH WHILE READING",
          "Drag up / down: scroll by hand. Tap: pause / continue. Swipe left / right: smaller / bigger font." },
        { "SCREENSAVER",
          "When reading is paused for a while (Settings, default 2 min), a green Matrix rain appears. "
          "Any key or touch continues reading." },
        { "SETTINGS",
          "Font (proportional / fixed width), font size, delay before scrolling starts, scrolling speed "
          "and the screensaver time. 2 / 8 select, 4 / 6 or tap change, 0 back. Settings are saved." },
        { "TROUBLESHOOTING",
          "\"CHYBA stahovani\" means the feed could not be downloaded (check Wi-Fi). "
          "\"zadne RSS polozky\" means the feed was empty or in an unsupported format." },
    };
    g_item_count = 0;
    for (unsigned i = 0; i < sizeof H / sizeof H[0] && g_item_count < MAX_ITEMS; i++){
        snprintf(g_items[g_item_count].title, MAX_LEN, "%s", H[i][0]);
        snprintf(g_items[g_item_count].description, MAX_LEN, "%s", H[i][1]);
        g_item_count++;
    }
}

// ---------------- radky textu (zalamovani podle sirky v pixelech) ----------------
typedef struct { char txt[ROW_CHARS]; unsigned short color; short item; } row_t;   // item = index zpravy (-1 mezera)
static row_t g_rows[MAX_ROWS];
static int g_cur_item = -1;
static int g_nrows = 0;
#define TXT_W (SCR_W - 2 * MARGIN_X - 4)

static void rows_add(const char *s, int len, unsigned short color){
    if (g_nrows >= MAX_ROWS) return;
    if (len >= ROW_CHARS) len = ROW_CHARS - 1;
    memcpy(g_rows[g_nrows].txt, s, len); g_rows[g_nrows].txt[len] = 0;
    g_rows[g_nrows].color = color; g_rows[g_nrows].item = g_cur_item; g_nrows++;
}
static void rows_wrap(const rf_font_t *f, const char *s, unsigned short color){
    while (*s == ' ') s++;
    while (*s){
        int w = 0, n = 0, last_sp = -1;
        while (s[n]){
            int cw = f->g[glyph_idx((unsigned char)s[n])].w;
            if (w + cw > TXT_W || n >= ROW_CHARS - 1) break;
            if (s[n] == ' ') last_sp = n;
            w += cw; n++;
        }
        if (!s[n]){ rows_add(s, n, color); return; }
        int cut = last_sp > 0 ? last_sp : n;
        if (cut <= 0) cut = 1;
        rows_add(s, cut, color);
        s += cut; while (*s == ' ') s++;
    }
}
static void build_rows(void){
    const rf_font_t *f = font_cur();
    g_nrows = 0;
    for (int i = 0; i < g_item_count; i++){
        g_cur_item = i;
        rows_wrap(f, g_items[i].title, g_items[i].link[0] ? COLOR_YELLOW : 0xFE60);
        rows_wrap(f, g_items[i].description, COLOR_WHITE);
        g_cur_item = -1;
        rows_add("", 0, COLOR_WHITE);
    }
}
static int line_h(void){ return font_cur()->h + 1; }

static void render_view(int pos, int paused, const char *note){
    memset(g_back, 0, sizeof g_back);
    const rf_font_t *f = font_cur();
    int lh = line_h();
    g_clip0 = VIEW_Y0; g_clip1 = VIEW_Y1;
    int r0 = pos / lh, off = pos % lh;
    for (int r = r0, y = VIEW_Y0 - off; r < g_nrows && y < VIEW_Y1; r++, y += lh)
        if (g_rows[r].txt[0]) draw_text(f, g_rows[r].txt, MARGIN_X, y, g_rows[r].color);
    g_clip0 = 0; g_clip1 = SCR_H;
    // posuvnik
    int total = g_nrows * lh, view = VIEW_Y1 - VIEW_Y0;
    if (total > view){
        int bh = view * view / total; if (bh < 8) bh = 8;
        int by = VIEW_Y0 + (view - bh) * pos / (total - view);
        back_fill(SCR_W - 3, VIEW_Y0, 2, view, 0x2104);
        back_fill(SCR_W - 3, by, 2, bh, COLOR_GRAY);
    }
    char st[48];
    int maxpos = total > view ? total - view : 0;
    int pct = maxpos ? pos * 100 / maxpos : 100;
    if (note) snprintf(st, sizeof st, "%s", note);
    else snprintf(st, sizeof st, "%sENTER/tuk = \xe8l\xe1nek  %3d%%", paused ? "PAUZA  " : "", pct);
    draw_status(st, paused ? COLOR_RED : COLOR_GREEN);
    back_flush();
}

// ---------------- Matrix screensaver ----------------
static int matrix_run(void){
    const rf_font_t *f = &RF_FONTS[1][0];                  // mono 10
    int cw = f->g[glyph_idx('M')].w, chh = f->h;
    int cols = SCR_W / cw, rows = SCR_H / chh + 1;
    static unsigned char ch[64][40]; static unsigned char br[64][40];
    static int head[64], speed[64], tick[64];
    unsigned seed = (unsigned)now_ms();
    #define RND() (seed = seed * 1103515245u + 12345u, (seed >> 16) & 0x7fff)
    for (int c = 0; c < cols && c < 64; c++){
        head[c] = -(int)(RND() % 30); speed[c] = 1 + RND() % 3; tick[c] = 0;
        for (int r = 0; r < rows && r < 40; r++){ ch[c][r] = 33 + RND() % 94; br[c][r] = 0; }
    }
    input_drain();
    for (;;){
        for (int c = 0; c < cols && c < 64; c++){
            for (int r = 0; r < rows && r < 40; r++) if (br[c][r]) br[c][r] = br[c][r] > 12 ? br[c][r] - 12 : 0;
            if (++tick[c] >= speed[c]){
                tick[c] = 0; head[c]++;
                if (head[c] >= 0 && head[c] < rows && head[c] < 40){ br[c][head[c]] = 255; ch[c][head[c]] = 33 + RND() % 94; }
                if (head[c] > rows + 12){ head[c] = -(int)(RND() % 20); speed[c] = 1 + RND() % 3; }
            }
            if (RND() % 20 == 0){ int r = RND() % (rows < 40 ? rows : 40); ch[c][r] = 33 + RND() % 94; }
        }
        memset(g_back, 0, sizeof g_back); g_clip0 = 0; g_clip1 = SCR_H;
        for (int c = 0; c < cols && c < 64; c++)
            for (int r = 0; r < rows && r < 40; r++){
                int b = br[c][r]; if (!b) continue;
                unsigned short col = (r == head[c]) ? 0xDFFB : (unsigned short)(((b >> 2) & 63) << 5);
                char s[2] = { (char)ch[c][r], 0 };
                draw_text(f, s, c * cw, r * chh, col);
            }
        back_flush();
        if (input_wait(60) != IN_NONE) break;              // cokoli = zpet ke cteni
    }
    #undef RND
    input_drain();
    return 0;
}

#include "browser.inc"

// ---------------- cteni ----------------
#define MANUAL_HOLD_MS 8000
#define END_HOLD_MS 4000

int start_scrolling(void)
{
    build_rows();
    printf("[INFO] radku: %d, font %s\n", g_nrows, font_cur()->name); FL();
    input_drain();
    int lh = line_h(), view = VIEW_Y1 - VIEW_Y0;
    int maxpos = g_nrows * lh > view ? g_nrows * lh - view : 0;
    long pos_q = 0;                                         // pozice v 1/256 px
    int paused = 0;
    long t_last = now_ms(), hold_until = t_last + DELAY_S[g_cfg.delay] * 1000L, idle_since = t_last;
    const char *note = NULL; long note_until = 0;
    for (;;){
        int pos = (int)(pos_q >> 8);
        render_view(pos, paused, note && now_ms() < note_until ? note : NULL);
        long t = now_ms();
        int scrolling = !paused && t >= hold_until && pos < maxpos;
        int in = input_wait(scrolling ? 30 : 250);
        long t2 = now_ms(); long dt = t2 - t_last; t_last = t2;
        if (in != IN_NONE) idle_since = t2;

        int resize = 0;
        switch (in){
            case IN_EXIT: case IN_MENU: return in;
            case IN_UP:   pos_q -= (long)lh << 8; hold_until = t2 + MANUAL_HOLD_MS; break;
            case IN_DOWN: pos_q += (long)lh << 8; hold_until = t2 + MANUAL_HOLD_MS; break;
            case IN_PGUP: case IN_LEFT:  pos_q -= (long)(view - lh) << 8; hold_until = t2 + MANUAL_HOLD_MS; break;
            case IN_PGDN: case IN_RIGHT: pos_q += (long)(view - lh) << 8; hold_until = t2 + MANUAL_HOLD_MS; break;
            case IN_OK:   paused = !paused; hold_until = t2; break;
            case IN_TAP: case IN_OPEN: {
                int it = -1;
                if (in == IN_TAP){
                    if (g_tap_y >= SCR_H - STATUS_H){ paused = !paused; hold_until = t2; break; }   // tuk na stavovy radek = pauza
                    int r = ((int)(pos_q >> 8) + g_tap_y - VIEW_Y0) / lh;
                    for (int k = r; k >= 0 && k > r - 3 && it < 0; k--) if (k < g_nrows) it = g_rows[k].item;   // tuk do mezery = zprava nad
                } else {
                    for (int k = (int)(pos_q >> 8) / lh; k < g_nrows && it < 0; k++) it = g_rows[k].item;
                }
                if (it >= 0 && it < g_item_count && g_items[it].link[0]){
                    int r = browser_run(g_items[it].link);
                    if (r == IN_EXIT) return IN_EXIT;
                    build_rows(); lh = line_h();                // pismo se mohlo zmenit
                    maxpos = g_nrows * lh > view ? g_nrows * lh - view : 0;
                    paused = 1; hold_until = now_ms(); idle_since = t_last = now_ms();
                    input_drain();
                }
                break;
            }
            case IN_DRAG:  pos_q -= (long)g_drag_dy << 8; g_drag_dy = 0; hold_until = t2 + MANUAL_HOLD_MS; break;
            case IN_SMALLER: case IN_SWIPE_L: if (g_cfg.size > 0){ g_cfg.size--; resize = 1; } break;
            case IN_BIGGER:  case IN_SWIPE_R: if (g_cfg.size < RF_NSIZES - 1){ g_cfg.size++; resize = 1; } break;
            default:
                if (!paused && t2 >= hold_until){
                    if (pos < maxpos){
                        pos_q += (long)SPEED_PX[g_cfg.speed] * dt * 256 / 1000;
                        if ((pos_q >> 8) >= maxpos){ pos_q = (long)maxpos << 8; hold_until = t2 + END_HOLD_MS; }
                    } else { pos_q = 0; hold_until = t2 + DELAY_S[g_cfg.delay] * 1000L; }   // znovu od zacatku
                }
                if (paused && MATRIX_S[g_cfg.matrix] && t2 - idle_since > MATRIX_S[g_cfg.matrix] * 1000L){
                    matrix_run();
                    paused = 0; idle_since = t_last = now_ms(); hold_until = t_last + 2000;
                }
        }
        if (resize){                                        // stejne misto v textu i s novym pismem
            int frac = maxpos ? (int)((pos_q >> 8) * 1000 / maxpos) : 0;
            build_rows(); cfg_save();
            lh = line_h(); maxpos = g_nrows * lh > view ? g_nrows * lh - view : 0;
            pos_q = ((long)maxpos * frac / 1000) << 8;
            static char nb[32]; snprintf(nb, sizeof nb, "pismo %s", font_cur()->name);
            note = nb; note_until = now_ms() + 1500; hold_until = now_ms() + MANUAL_HOLD_MS;
        }
        if (pos_q < 0) pos_q = 0;
        if ((pos_q >> 8) > maxpos) pos_q = (long)maxpos << 8;
    }
}

// ---------------- nastaveni ----------------
static void settings_screen(void){
    int sel = 0;
    input_drain();
    for (;;){
        char v[5][40];
        snprintf(v[0], 40, "%s", g_cfg.family ? "pevn\xe1 \xb9\xed\xf8ka" : "proporcion\xe1ln\xed");
        snprintf(v[1], 40, "%d px", RF_FONTS[g_cfg.family][g_cfg.size].size);
        snprintf(v[2], 40, "%d s", DELAY_S[g_cfg.delay]);
        snprintf(v[3], 40, "%d px/s", SPEED_PX[g_cfg.speed]);
        if (MATRIX_S[g_cfg.matrix]) snprintf(v[4], 40, "po %d min", MATRIX_S[g_cfg.matrix] / 60); else snprintf(v[4], 40, "vypnuto");
        static const char *L[5] = { "P\xedsmo", "Velikost", "Start rolov\xe1n\xed", "Rychlost", "Matrix p\xf8i pauze" };
        memset(g_back, 0, sizeof g_back); g_clip0 = 0; g_clip1 = SCR_H;
        draw_text(font_ui(), "Nastaven\xed / Settings", MARGIN_X, 3, COLOR_RED);
        back_fill(0, 20, SCR_W, 1, COLOR_DGRAY);
        int rh = 34;
        for (int i = 0; i < 5; i++){
            int y = 28 + i * rh;
            if (i == sel) back_fill(0, y - 2, SCR_W, rh - 2, COLOR_SEL_BG);
            draw_text(font_ui(), L[i], MARGIN_X, y, COLOR_GRAY);
            char s[48]; snprintf(s, sizeof s, "< %s >", v[i]);
            draw_text(font_ui(), s, MARGIN_X + 20, y + 15, i == sel ? COLOR_YELLOW : COLOR_WHITE);
        }
        // ukazka pisma
        back_fill(0, 200, SCR_W, 1, COLOR_DGRAY);
        g_clip0 = 202; g_clip1 = SCR_H - STATUS_H;
        draw_text(font_cur(), "P\xf8\xedli\xb9 \xbelu\xbbou\xe8k\xfd k\xf9\xf2 \xfap\xecl", MARGIN_X, 206, COLOR_YELLOW);
        draw_text(font_cur(), "\xef\xe1""belsk\xe9 \xf3""dy - gyp, jq 0123", MARGIN_X, 206 + line_h(), COLOR_WHITE);
        draw_text(font_cur(), "Za\xbf\xf3\xb3\xe6 g\xea\xb6l\xb1 ja\xbc\xf1", MARGIN_X, 206 + 2 * line_h(), COLOR_WHITE);
        g_clip0 = 0; g_clip1 = SCR_H;
        draw_status("2/8 4/6 zm\xecna 0=zp\xect", COLOR_GREEN);
        back_flush();

        int in = input_wait(1000), dir = 0;
        switch (in){
            case IN_UP: sel = (sel + 4) % 5; break;
            case IN_DOWN: sel = (sel + 1) % 5; break;
            case IN_LEFT: case IN_SWIPE_L: dir = -1; break;
            case IN_RIGHT: case IN_OK: case IN_OPEN: case IN_SWIPE_R: dir = +1; break;
            case IN_TAP:
                if (g_tap_y >= 26 && g_tap_y < 26 + 5 * rh){ sel = (g_tap_y - 26) / rh; dir = g_tap_x < SCR_W / 3 ? -1 : +1; }
                else if (g_tap_y >= SCR_H - STATUS_H){ cfg_save(); return; }
                break;
            case IN_MENU: case IN_EXIT: cfg_save(); return;
        }
        if (dir){
            switch (sel){
                case 0: g_cfg.family = !g_cfg.family; break;
                case 1: g_cfg.size = (g_cfg.size + dir + RF_NSIZES) % RF_NSIZES; break;
                case 2: g_cfg.delay = (g_cfg.delay + dir + NDELAY) % NDELAY; break;
                case 3: g_cfg.speed = (g_cfg.speed + dir + NSPEED) % NSPEED; break;
                case 4: g_cfg.matrix = (g_cfg.matrix + dir + NMATRIX) % NMATRIX; break;
            }
        }
    }
}

// ---------------- automaticky test HTTPS (hodiny autorun.flag + rsstest.flag) ----------------
static void https_selftest(void){
    FILE *lg = fopen("/tmp/rsstest.log", "w");
    int ok = 0, n = 0, np = 0, pok = 0;
    long tw = now_ms();
    for (int w = 0; now_ms() - tw < 120000; w++){
        char m[32]; snprintf(m, sizeof m, "cekam na sit %ld s", (now_ms() - tw) / 1000);
        show_message("HTTPS test", m, COLOR_WHITE);
        int route = 0; FILE *rf = fopen("/proc/net/route", "r");
        if (rf){ char l[160]; while (fgets(l, sizeof l, rf)) if (strstr(l, "\t00000000\t")) route = 1; fclose(rf); }
        if (!route){ if (lg && w % 10 == 0){ fprintf(lg, "net wait %ld s: no default route (Wi-Fi off?)\n", (now_ms() - tw) / 1000); fflush(lg); } sleep(1); continue; }
        char e2[64];
        if (web_get("http://www.bbc.co.uk/", "/tmp/rsstest.net", e2, sizeof e2) == 0 || !strncmp(e2, "HTTP", 4)) break;
        if (lg){ fprintf(lg, "net wait %ld s: %s\n", (now_ms() - tw) / 1000, e2); fflush(lg); }
        sleep(1);
    }
    for (int i = 0; i < NFEEDS; i++){
        if (!FEEDS[i].url || !strcmp(FEEDS[i].url, FEED_HELP) || !strcmp(FEEDS[i].url, FEED_SETTINGS)) continue;
        char m[48]; snprintf(m, sizeof m, "%d: %s", n + 1, FEEDS[i].name);
        show_message("HTTPS test", m, COLOR_WHITE);
        char err[64] = ""; long t0 = now_ms();
        int r = web_get(FEEDS[i].url, RSS_FILE, err, sizeof err);
        long ms = now_ms() - t0;
        int items = 0;
        if (r == 0){ parse_rss_titles(RSS_FILE); items = g_item_count; }
        n++; if (r == 0 && items > 0) ok++;
        if (lg){ fprintf(lg, "%-20s %s %5ld ms items=%2d %s\n", FEEDS[i].name, r == 0 ? "OK  " : "FAIL", ms, items, err); fflush(lg); }
        // 1. clanek v prohlizeci (HTTPS + gzip + HTML)
        if (items > 0 && g_items[0].link[0]){
            if (!g_br){ g_br = malloc(sizeof(brow_t) * BR_MAX_ROWS); g_links = malloc(BR_URL * BR_MAX_LINKS); }
            snprintf(g_br_url, sizeof g_br_url, "%s", g_items[0].link);
            web_content_type[0] = 0; t0 = now_ms();
            int pr = web_get(g_items[0].link, BR_HTML_FILE, err, sizeof err);
            if (pr == 0){ if (web_final_url[0]) snprintf(g_br_url, sizeof g_br_url, "%s", web_final_url); br_load_file(); }
            np++; if (pr == 0 && g_brn > 20) pok++;
            if (lg){ fprintf(lg, "   clanek %s %5ld ms rows=%d links=%d %s\n", pr == 0 ? "OK  " : "FAIL", now_ms() - t0, pr == 0 ? g_brn : 0, pr == 0 ? g_nlinks : 0, pr ? err : ""); fflush(lg); }
        }
    }
    if (lg){ fprintf(lg, "CLANKY: %d/%d (>20 radku)\nRSSTEST: %d/%d OK\n", pok, np, ok, n); fclose(lg); }
}

// ------------------------------------------------------------
#ifndef RSS_HOSTTEST
void _init(void)
{
    printf("[START] RSS ctecka v2 (https, fonty, dotyk)\n"); FL();
    setenv("TZ", "UTC0", 1);                        // jadro drzi MISTNI cas (jako HODINy)
    tzset();
    if (fb_init() != 0) return;
    cfg_load();

    if (access("/data/app/MAINAPP/rsstest.flag", F_OK) == 0){
        unlink("/data/app/MAINAPP/rsstest.flag");
        https_selftest();
        return;
    }
    input_open_all();

    int sel = 3;                                    // Spectristi
    for (;;){
        int r = source_menu(sel);
        if (r < 0) break;
        sel = r;
        if (!strcmp(FEEDS[sel].url, FEED_SETTINGS)){ settings_screen(); continue; }
        if (!strcmp(FEEDS[sel].url, FEED_HELP)){
            load_help();
            if (start_scrolling() == IN_EXIT) break;
            continue;
        }
        char msg[48]; snprintf(msg, sizeof msg, "%s", FEEDS[sel].name);
        show_message("Stahuji RSS (https)...", msg, COLOR_WHITE);
        char err[64]; long t0 = now_ms();
        if (web_get(FEEDS[sel].url, RSS_FILE, err, sizeof err) != 0){
            printf("[HTTPS] %s: %s -> proxy\n", FEEDS[sel].url, err); FL();
            char m2[64]; snprintf(m2, sizeof m2, "https: %s, zkousim proxy", err);
            show_message("Stahuji RSS pres proxy...", m2, COLOR_YELLOW);
            if (download_rss_via_proxy(FEEDS[sel].url, RSS_FILE) != 0){
                show_message("CHYBA stahovani!", msg, COLOR_RED);
                sleep(3);
                continue;
            }
        } else { printf("[HTTPS] OK za %ld ms\n", now_ms() - t0); FL(); }
        show_message("RSS OK - zpracov\xe1v\xe1m...", msg, COLOR_GREEN);
        parse_rss_titles(RSS_FILE);
        if (g_item_count == 0){
            show_message("CHYBA: \xbe\xe1""dn\xe9 RSS polo\xbeky.", msg, COLOR_RED);
            sleep(3);
            continue;
        }
        if (start_scrolling() == IN_EXIT) break;
    }
    input_close_all();
    printf("[OK] Ukoncuji program.\n"); FL();
}

int main(){
    _init();
    if (fb_ptr) munmap(fb_ptr, finfo.line_length * vinfo.yres);
    if (fbfd >= 0) close(fbfd);
    return 0;
}
#endif
