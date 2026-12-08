// browser.inc - jednoduchy textovy prohlizec pro RSS ctecku (vlozeno do rss_ui.inc)
// Stahne stranku (https_get.c), HTML -> text s odstavci, nadpisy a odkazy, zobrazi stejnym
// pismem jako ctecka. "Ctenarsky rezim": ma-li stranka <article>, zobrazi se jen clanek.
//   2/8 radek, 1/7 stranka, 4/6 predchozi/dalsi odkaz, 5/ENTER otevrit odkaz, 3/9 pismo,
//   0 zpet (historie), X konec.  Dotyk: tah = rolovani, tuk na odkaz = otevrit,
//   tuk na stavovy radek = zpet, svih doleva/doprava = pismo.
extern char web_final_url[1024];
extern char web_content_type[128];
void web_resolve(const char *base, const char *loc, char *out, int ol);

#define BR_HTML_FILE "/tmp/page.html"
#define BR_MAX_HTML (2 * 1024 * 1024)
#define BR_MAX_ROWS 4000
#define BR_MAX_LINKS 1500
#define BR_URL 400
enum { BC_TEXT, BC_HEAD, BC_LINK, BC_DIM, BC_TITLE };
static const unsigned short BR_COLORS[] = { COLOR_WHITE, COLOR_YELLOW, COLOR_CYAN, COLOR_GRAY, 0xFD20 };

typedef struct { char txt[ROW_CHARS]; uint8_t col[ROW_CHARS]; uint16_t lnk[ROW_CHARS]; } brow_t;   // lnk 0 = zadny
static brow_t *g_br;
static int g_brn;
static char (*g_links)[BR_URL];
static int g_nlinks;
static char g_br_url[1024], g_br_title[160];

// ---------------- sazba (zalamovani slov podle sirky v pixelech) ----------------
static struct { char c[ROW_CHARS]; uint8_t col[ROW_CHARS]; uint16_t lnk[ROW_CHARS]; int n, w; } g_fl, g_fw;
static int g_fl_space = 0, g_fl_blank = 1;
static void fl_emit(void){
    if (g_brn >= BR_MAX_ROWS) return;
    brow_t *r = &g_br[g_brn++];
    memcpy(r->txt, g_fl.c, g_fl.n); r->txt[g_fl.n] = 0;
    memcpy(r->col, g_fl.col, g_fl.n); memcpy(r->lnk, g_fl.lnk, g_fl.n * sizeof(uint16_t));
    g_fl_blank = g_fl.n == 0;
    g_fl.n = g_fl.w = 0; g_fl_space = 0;
}
static void fl_word_commit(void){
    if (!g_fw.n) return;
    const rf_font_t *f = font_cur();
    int sw = (g_fl_space && g_fl.n) ? f->g[0].w : 0;
    if (g_fl.n && (g_fl.w + sw + g_fw.w > TXT_W || g_fl.n + 1 + g_fw.n >= ROW_CHARS)) { fl_emit(); sw = 0; }
    if (sw){ g_fl.c[g_fl.n] = ' '; g_fl.col[g_fl.n] = g_fw.col[0]; g_fl.lnk[g_fl.n] = (g_fw.lnk[0] && g_fl.n && g_fl.lnk[g_fl.n - 1] == g_fw.lnk[0]) ? g_fw.lnk[0] : 0; g_fl.n++; g_fl.w += sw; }
    for (int i = 0; i < g_fw.n; i++){
        int cw = f->g[glyph_idx((unsigned char)g_fw.c[i])].w;
        if (g_fl.w + cw > TXT_W || g_fl.n >= ROW_CHARS - 1) fl_emit();   // slovo delsi nez radek
        g_fl.c[g_fl.n] = g_fw.c[i]; g_fl.col[g_fl.n] = g_fw.col[i]; g_fl.lnk[g_fl.n] = g_fw.lnk[i];
        g_fl.n++; g_fl.w += cw;
    }
    g_fw.n = g_fw.w = 0; g_fl_space = 0;
}
// text v ISO-8859-2, mezery uz sloucene
static void fl_text(const char *s, int col, int lnk){
    const rf_font_t *f = font_cur();
    for (; *s; s++){
        if (*s == ' '){ fl_word_commit(); g_fl_space = 1; continue; }
        if (g_fw.n >= ROW_CHARS - 1) fl_word_commit();
        g_fw.c[g_fw.n] = *s; g_fw.col[g_fw.n] = col; g_fw.lnk[g_fw.n] = lnk; g_fw.n++;
        g_fw.w += f->g[glyph_idx((unsigned char)*s)].w;
    }
}
static void fl_break(int blank){
    fl_word_commit();
    if (g_fl.n) fl_emit();
    if (blank && !g_fl_blank) fl_emit();
    g_fl_space = 0;
}

// ---------------- HTML -> text ----------------
static int tag_is(const char *name, const char *list){     // list = "|p|div|li|"
    char k[24]; snprintf(k, sizeof k, "|%s|", name);
    return strstr(list, k) != NULL;
}
static const char *ci_find(const char *h, const char *end, const char *needle){
    size_t n = strlen(needle);
    for (; h + n <= end; h++) if (!strncasecmp(h, needle, n)) return h;
    return NULL;
}
// hodnota atributu z textu tagu (mezi < a >)
static int attr_get(const char *t, const char *te, const char *name, char *out, int ol){
    size_t n = strlen(name);
    for (const char *p = t; p + n < te; p++){
        if (strncasecmp(p, name, n) || (p > t && isalnum((unsigned char)p[-1]))) continue;
        const char *q = p + n; while (q < te && *q == ' ') q++;
        if (q >= te || *q != '=') continue;
        q++; while (q < te && *q == ' ') q++;
        char quote = (*q == '"' || *q == '\'') ? *q++ : 0;
        int k = 0;
        while (q < te && (quote ? *q != quote : (*q != ' ' && *q != '>')) && k < ol - 1) out[k++] = *q++;
        out[k] = 0;
        return 1;
    }
    return 0;
}
static int link_add(const char *href){
    if (!href[0] || href[0] == '#' || !strncasecmp(href, "javascript:", 11) || !strncasecmp(href, "mailto:", 7) || !strncasecmp(href, "tel:", 4)) return 0;
    if (g_nlinks >= BR_MAX_LINKS) return 0;
    char tmp[1024], h2[800]; int k = 0;
    for (const char *s = href; *s && k < (int)sizeof h2 - 1; ){          // &amp; v href
        if (!strncmp(s, "&amp;", 5)){ h2[k++] = '&'; s += 5; } else h2[k++] = *s++;
    }
    h2[k] = 0;
    web_resolve(g_br_url, h2, tmp, sizeof tmp);
    if (strncmp(tmp, "http", 4)) return 0;
    snprintf(g_links[g_nlinks], BR_URL, "%s", tmp);
    return ++g_nlinks;                                                 // id = index + 1
}
// usek textu (UTF-8 s entitami) -> ISO-8859-2, mezery sloucene, okrajove zachovane
static void text_run(const char *s, const char *e, int col, int lnk, int pre){
    while (s < e){
        const char *ce = e;
        if (ce - s > 3000){ ce = s + 3000; while (ce > s + 2000 && *ce != ' ') ce--; }
        char seg[3100]; int n = ce - s; memcpy(seg, s, n); seg[n] = 0;
        int lead = n && isspace((unsigned char)seg[0]), trail = n && isspace((unsigned char)seg[n - 1]);
        static char out[4096];
        utf8_to_iso8859_2(seg, out, sizeof out);
        if (lead) g_fl_space = 1, fl_word_commit(), g_fl_space = 1;
        if (pre) fl_text(out, col, lnk); else fl_text(out, col, lnk);
        if (trail){ fl_word_commit(); g_fl_space = 1; }
        s = ce;
    }
}
// zvoli cast stranky: nejvetsi <article> (podle poctu <p), jinak <main>, jinak <body>
static void pick_region(const char *h, const char *he, const char **rs, const char **re){
    *rs = h; *re = he;
    const char *b = ci_find(h, he, "<body"); if (b) *rs = b;
    const char *best = NULL, *best_e = NULL; int best_p = 0;
    for (const char *a = *rs; (a = ci_find(a, he, "<article")); a += 8){
        const char *ae = ci_find(a, he, "</article"); if (!ae) ae = he;
        int np = 0; for (const char *p = a; (p = ci_find(p, ae, "<p")) && p < ae; p += 2) if (p[2] == '>' || p[2] == ' ') np++;
        if (np > best_p){ best_p = np; best = a; best_e = ae; }
    }
    if (best && best_p >= 3){ *rs = best; *re = best_e; return; }
    const char *m = ci_find(*rs, he, "<main");
    if (m){ const char *me = ci_find(m, he, "</main"); *rs = m; if (me) *re = me; }
}
static void html_layout(const char *h, int len){
    const char *he = h + len;
    g_brn = 0; g_nlinks = 0; g_fl.n = g_fl.w = g_fw.n = g_fw.w = 0; g_fl_space = 0; g_fl_blank = 1;
    g_br_title[0] = 0;
    const char *t = ci_find(h, he, "<title");
    if (t && (t = strchr(t, '>'))){
        const char *te = ci_find(t, he, "</title");
        if (te && te - t < 600){ char tmp[600]; int n = te - t - 1; memcpy(tmp, t + 1, n); tmp[n] = 0; utf8_to_iso8859_2(tmp, g_br_title, sizeof g_br_title); }
    }
    if (g_br_title[0]){ fl_text(g_br_title, BC_TITLE, 0); fl_break(1); }
    const char *rs, *re; pick_region(h, he, &rs, &re);
    int col = BC_TEXT, lnk = 0, pre = 0, head = 0;
    const char *p = rs;
    while (p < re && g_brn < BR_MAX_ROWS){
        if (*p != '<'){
            const char *q = p; while (q < re && *q != '<') q++;
            text_run(p, q, lnk ? BC_LINK : head ? BC_HEAD : col, lnk, pre);
            p = q; continue;
        }
        if (!strncmp(p, "<!--", 4)){ const char *e = strstr(p, "-->"); p = e ? e + 3 : re; continue; }
        // jmeno tagu
        const char *q = p + 1; int close = 0;
        if (*q == '/'){ close = 1; q++; }
        char name[24]; int k = 0;
        while (q < re && (isalnum((unsigned char)*q) || *q == '-') && k < 23) name[k++] = tolower((unsigned char)*q++);
        name[k] = 0;
        const char *te = q; char quote = 0;
        while (te < re && (quote || *te != '>')){ if (*te == '"' || *te == '\''){ if (!quote) quote = *te; else if (quote == *te) quote = 0; } te++; }
        if (!k){ p = te < re ? te + 1 : re; continue; }          // <!DOCTYPE, <?xml ...
        // obsah techto tagu cely preskocit
        if (!close && tag_is(name, "|script|style|noscript|svg|template|iframe|nav|footer|aside|form|button|select|head|figure|video|audio|canvas|object|")){
            char ct[32]; snprintf(ct, sizeof ct, "</%s", name);
            const char *e = ci_find(te, re, ct);
            p = e ? (strchr(e, '>') ? strchr(e, '>') + 1 : re) : re;
            continue;
        }
        if (tag_is(name, "|h1|h2|h3|h4|h5|h6|")){ fl_break(1); head = !close; }
        else if (tag_is(name, "|p|blockquote|ul|ol|table|dl|section|article|header|")) fl_break(1);
        else if (tag_is(name, "|br|div|tr|dd|dt|figcaption|main|hr|")) fl_break(0);
        else if (!strcmp(name, "li")){ fl_break(0); if (!close) fl_text("- ", BC_DIM, 0); }
        else if (!strcmp(name, "pre")){ fl_break(1); pre = !close; }
        else if (!strcmp(name, "a")){
            if (close) lnk = 0;
            else { char href[800] = ""; attr_get(q, te, "href", href, sizeof href); lnk = link_add(href); }
        }
        else if (!strcmp(name, "img") && !close){
            char alt[200] = "";
            if (attr_get(q, te, "alt", alt, sizeof alt) && alt[0]){ static char a2[400]; utf8_to_iso8859_2(alt, a2, sizeof a2); fl_word_commit(); g_fl_space = 1; fl_text("[", BC_DIM, lnk); fl_text(a2, BC_DIM, lnk); fl_text("]", BC_DIM, lnk); g_fl_space = 1; }
        }
        p = te < re ? te + 1 : re;
    }
    fl_break(1);
    if (re < he && g_brn < BR_MAX_ROWS){ fl_text("(zobrazen jen hlavni clanek stranky)", BC_DIM, 0); fl_break(0); }
}

// cela stranka: soubor -> (prevod kodovani) -> sazba
static int br_load_file(void){
    FILE *f = fopen(BR_HTML_FILE, "rb"); if (!f) return -1;
    char *h = malloc(BR_MAX_HTML + 1); if (!h){ fclose(f); return -1; }
    int n = fread(h, 1, BR_MAX_HTML, f); fclose(f); h[n] = 0;
    // kodovani: Content-Type nebo <meta charset>; vse krome UTF-8 prevest na UTF-8
    char cs[40] = "";
    const char *c = strcasestr(web_content_type, "charset=");
    if (c) sscanf(c + 8, "%39[^; \"'\r\n]", cs);
    if (!cs[0]){ const char *m = strcasestr(h, "charset="); if (m && m - h < 4000){ m += 8; if (*m == '"' || *m == '\'') m++; sscanf(m, "%39[^; \"'/>]", cs); } }
    if (cs[0] && strcasecmp(cs, "utf-8") && strcasecmp(cs, "utf8")){
        iconv_t cv = iconv_open("UTF-8", cs);
        if (cv != (iconv_t)-1){
            size_t ol = (size_t)n * 2 + 16; char *u = malloc(ol + 1);
            if (u){ char *ip = h, *op = u; size_t il = n, left = ol; iconv(cv, &ip, &il, &op, &left); *op = 0; free(h); h = u; n = op - u; }
            iconv_close(cv);
        }
    }
    html_layout(h, n);
    free(h);
    printf("[BR] %s: %d radku, %d odkazu, kodovani '%s'\n", g_br_url, g_brn, g_nlinks, cs); FL();
    return 0;
}

static int br_fetch(const char *url){
    snprintf(g_br_url, sizeof g_br_url, "%s", url);
    char m[44]; snprintf(m, sizeof m, "%.40s", url + (strstr(url, "://") ? strstr(url, "://") - url + 3 : 0));
    show_message("Na\xe8\xedt\xe1m str\xe1nku...", m, COLOR_WHITE);
    char err[64];
    web_content_type[0] = 0;
    if (web_get(url, BR_HTML_FILE, err, sizeof err) != 0){
        show_message("Str\xe1nku nelze na\xe8\xedst:", err, COLOR_RED);
        sleep(2);
        return -1;
    }
    if (web_final_url[0]) snprintf(g_br_url, sizeof g_br_url, "%s", web_final_url);
    show_message("Zpracov\xe1v\xe1m str\xe1nku...", m, COLOR_GREEN);
    return br_load_file();
}

// ---------------- zobrazeni ----------------
static int br_char_w(char c){ return font_cur()->g[glyph_idx((unsigned char)c)].w; }
static void br_render(int pos, int focus){
    memset(g_back, 0, sizeof g_back);
    const rf_font_t *f = font_cur();
    int lh = line_h();
    g_clip0 = VIEW_Y0; g_clip1 = VIEW_Y1;
    int r0 = pos / lh, off = pos % lh;
    for (int r = r0, y = VIEW_Y0 - off; r < g_brn && y < VIEW_Y1; r++, y += lh){
        brow_t *row = &g_br[r];
        int x = MARGIN_X;
        for (int i = 0; row->txt[i]; i++){
            int w = br_char_w(row->txt[i]);
            unsigned short c = BR_COLORS[row->col[i]];
            if (row->lnk[i] && row->lnk[i] == focus){ back_fill(x, y, w, lh, COLOR_SEL_BG); c = COLOR_YELLOW; }
            char s[2] = { row->txt[i], 0 };
            draw_text(f, s, x, y, c);
            if (row->lnk[i] && row->txt[i] != ' ') back_fill(x, y + f->asc + 1, w, 1, row->lnk[i] == focus ? COLOR_YELLOW : 0x0410);   // podtrzeni
            x += w;
        }
    }
    g_clip0 = 0; g_clip1 = SCR_H;
    int total = g_brn * lh, view = VIEW_Y1 - VIEW_Y0;
    if (total > view){
        int bh = view * view / total; if (bh < 8) bh = 8;
        int by = VIEW_Y0 + (view - bh) * pos / (total - view);
        back_fill(SCR_W - 3, VIEW_Y0, 2, view, 0x2104);
        back_fill(SCR_W - 3, by, 2, bh, COLOR_GRAY);
    }
    int maxpos = total > view ? total - view : 0;
    char st[48]; snprintf(st, sizeof st, "0 zp\xect 4/6 odkaz 5 otev\xf8\xedt %3d%%", maxpos ? pos * 100 / maxpos : 100);
    draw_status(st, COLOR_GREEN);
    back_flush();
}
// prvni/posledni radek odkazu
static int br_link_row(int id, int last){
    int found = -1;
    for (int r = 0; r < g_brn; r++) for (int i = 0; g_br[r].txt[i]; i++) if (g_br[r].lnk[i] == id){ if (!last) return r; found = r; break; }
    return found;
}
// dalsi/predchozi odkaz (v poradi radku) od aktualniho; start = viditelna oblast
static int br_next_link(int focus, int dir, int pos){
    int lh = line_h(), view = VIEW_Y1 - VIEW_Y0;
    int first_vis = pos / lh, last_vis = (pos + view) / lh - 1;
    int seen_focus = focus == 0;
    if (dir > 0){
        int start = focus ? br_link_row(focus, 0) : first_vis;
        if (focus && (start < first_vis || start > last_vis)){ start = first_vis; seen_focus = 1; }
        for (int r = start < 0 ? 0 : start; r < g_brn; r++)
            for (int i = 0; g_br[r].txt[i]; i++){
                int l = g_br[r].lnk[i];
                if (!l) continue;
                if (!seen_focus){ if (l == focus) seen_focus = 1; continue; }
                if (l != focus) return l;
            }
    } else {
        int start = focus ? br_link_row(focus, 0) : last_vis;
        if (focus && (start < first_vis || start > last_vis)){ start = last_vis; seen_focus = 1; }
        if (start >= g_brn) start = g_brn - 1;
        for (int r = start; r >= 0; r--)
            for (int i = (int)strlen(g_br[r].txt) - 1; i >= 0; i--){
                int l = g_br[r].lnk[i];
                if (!l) continue;
                if (!seen_focus){ if (l == focus) seen_focus = 1; continue; }
                if (l != focus) return l;
            }
    }
    return focus;
}
static int br_hit(int tx, int ty, int pos){
    int lh = line_h();
    if (ty < VIEW_Y0 || ty >= VIEW_Y1) return 0;
    int r = (pos + ty - VIEW_Y0) / lh;
    if (r < 0 || r >= g_brn) return 0;
    int x = MARGIN_X;
    for (int i = 0; g_br[r].txt[i]; i++){
        int w = br_char_w(g_br[r].txt[i]);
        if (tx >= x - 2 && tx < x + w + 2 && g_br[r].lnk[i]) return g_br[r].lnk[i];
        x += w;
    }
    return 0;
}

// vraci IN_MENU (zpet do ctecky) nebo IN_EXIT
static int browser_run(const char *start_url){
    if (!g_br){ g_br = malloc(sizeof(brow_t) * BR_MAX_ROWS); g_links = malloc(BR_URL * BR_MAX_LINKS); }
    if (!g_br || !g_links) return IN_MENU;
    static struct { char url[BR_URL]; int pos; } hist[16];
    int nh = 0;
    if (br_fetch(start_url) != 0) return IN_MENU;
    int pos = 0, focus = 0;
    input_drain();
    for (;;){
        int lh = line_h(), view = VIEW_Y1 - VIEW_Y0;
        int maxpos = g_brn * lh > view ? g_brn * lh - view : 0;
        if (pos > maxpos) pos = maxpos;
        if (pos < 0) pos = 0;
        br_render(pos, focus);
        int in = input_wait(1000);
        const char *go = NULL; int back = 0;
        switch (in){
            case IN_EXIT: return IN_EXIT;
            case IN_MENU: back = 1; break;
            case IN_UP:   pos -= lh; break;
            case IN_DOWN: pos += lh; break;
            case IN_PGUP: pos -= view - lh; break;
            case IN_PGDN: pos += view - lh; break;
            case IN_DRAG: pos -= g_drag_dy; g_drag_dy = 0; break;
            case IN_LEFT: case IN_RIGHT: {
                focus = br_next_link(focus, in == IN_RIGHT ? 1 : -1, pos);
                int r = focus ? br_link_row(focus, 0) : -1;
                if (r >= 0){
                    int y = r * lh;
                    if (y < pos) pos = y - lh;
                    if (y + lh > pos + view) pos = y + 2 * lh - view;
                }
                break;
            }
            case IN_OK: case IN_OPEN: if (focus) go = g_links[focus - 1]; break;
            case IN_TAP: {
                if (g_tap_y >= SCR_H - STATUS_H){ back = 1; break; }
                int l = br_hit(g_tap_x, g_tap_y, pos);
                if (l){ focus = l; br_render(pos, focus); go = g_links[l - 1]; }
                break;
            }
            case IN_SMALLER: case IN_SWIPE_L: case IN_BIGGER: case IN_SWIPE_R: {
                int ns = g_cfg.size + ((in == IN_SMALLER || in == IN_SWIPE_L) ? -1 : 1);
                if (ns >= 0 && ns < RF_NSIZES){
                    int frac = maxpos ? pos * 1000 / maxpos : 0;
                    g_cfg.size = ns; cfg_save();
                    br_load_file();
                    lh = line_h(); maxpos = g_brn * lh > view ? g_brn * lh - view : 0;
                    pos = maxpos * frac / 1000;
                }
                break;
            }
        }
        if (go){
            char next[BR_URL]; snprintf(next, sizeof next, "%s", go);
            if (nh == 16){ memmove(hist, hist + 1, sizeof hist[0] * 15); nh = 15; }
            snprintf(hist[nh].url, BR_URL, "%s", g_br_url); hist[nh].pos = pos; nh++;
            if (br_fetch(next) == 0){ pos = 0; focus = 0; }
            else { nh--; br_load_file(); }               // nepovedlo se: zustat na strance
            input_drain();
        }
        if (back){
            if (!nh) return IN_MENU;
            nh--;
            if (br_fetch(hist[nh].url) == 0){ pos = hist[nh].pos; focus = 0; }
            else return IN_MENU;
            input_drain();
        }
    }
}
