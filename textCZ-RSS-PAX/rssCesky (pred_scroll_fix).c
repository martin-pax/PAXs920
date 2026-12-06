// rssCesky.c – RSS načítané přes proxy + česky + SKROLOVÁNÍ A VŠE ROTACE 270°

#define FB_DEV "/dev/fb"
#define PROXY_IP "90.181.7.141"
#define PROXY_PORT 64080
#define RSS_URL "https://api-web.novinky.cz/v1/timelines/62baab43a1bac57b7436dc07?xml=rss"
#define MAX_ITEMS 50 
#define MAX_LEN 256 

#include <stdio.h>
#include <sys/mman.h>
#include <iconv.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <linux/input.h> 
#include <poll.h> // TOTO JE KLÍČOVÝ ŘÁDEK pro definici pollfd a POLLIN

// ------------------------------------------------------------
// NAČTI fontCZ.h
// ------------------------------------------------------------
#include "fontCZ.h" 

// ------------------------------------------------------------
// Barevné konstanty a Velikost Písma 
// POZOR: Používáme FONT_HEIGHT a FONT_WIDTH definované v fontCZ.h!
// ------------------------------------------------------------
#define FONT_SIZE 1
#define LINE_WIDTH (FONT_HEIGHT * FONT_SIZE + 1) // Používáme šířku pro posun

#define COLOR_YELLOW 0xFFE0
#define COLOR_WHITE 0xFFFF
#define COLOR_RED 0xF800
#define COLOR_GREEN 0x07E0

// ------------------------------------------------------------
// Struktura pro uložení RSS položky
// ------------------------------------------------------------
typedef struct {
    char title[MAX_LEN];
    char description[MAX_LEN];
} rss_item_t;

// Globální pole pro položky a jejich počet
rss_item_t g_items[MAX_ITEMS];
int g_item_count = 0;

// ------------------------------------------------------------
// Framebuffer pointer
// ------------------------------------------------------------
static int fbfd = -1;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static unsigned short *fb_ptr = NULL;

// ------------------------------------------------------------
static inline void FL(void){ fflush(stdout); }
// ------------------------------------------------------------

// ------------------------------------------------------------
// Inicializace framebufferu
// ------------------------------------------------------------
int fb_init(void) {
    fbfd = open(FB_DEV, O_RDWR);
    if (fbfd < 0) { perror("open fb"); return -1; }
    if (ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        perror("FBIOGET_FSCREENINFO"); return -1;
    }
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        perror("FBIOGET_VSCREENINFO"); return -1;
    }
    size_t fb_size = finfo.line_length * vinfo.yres;
    fb_ptr = mmap(0, fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fb_ptr == MAP_FAILED) { perror("mmap"); return -1; }
    printf("[INFO] FB %ux%u %u bpp\n", vinfo.xres, vinfo.yres, vinfo.bits_per_pixel); FL();
    return 0;
}

// ------------------------------------------------------------
// Vymaz displej
// ------------------------------------------------------------
void fb_clear(unsigned short color) {
    for (int y = 0; y < vinfo.yres; y++) {
        for (int x = 0; x < vinfo.xres; x++) {
            fb_ptr[y * (finfo.line_length/2) + x] = color;
        }
    }
}

// ------------------------------------------------------------
// Stáhni RSS přes HTTP-proxy
// ------------------------------------------------------------
int download_rss_via_proxy(const char *rss_url, const char *outfile)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); return -1; }
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(PROXY_PORT);

    if (inet_pton(AF_INET, PROXY_IP, &sa.sin_addr) != 1) { perror("inet_pton"); close(s); return -1; }
    if (connect(s, (struct sockaddr*)&sa, sizeof(sa)) < 0) { perror("connect"); close(s); return -1; }

    char req[1024];
    snprintf(req, sizeof(req), "GET /?url=%s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", rss_url, PROXY_IP);
    send(s, req, strlen(req), 0);

    FILE *f = fopen(outfile, "wb");
    if (!f) { perror("fopen"); close(s); return -1; }

    char buf[4096];
    int header = 1;
    int hdr_pos = 0;
    const char *delim = "\r\n\r\n";

    while (1) {
        ssize_t r = recv(s, buf, sizeof(buf), 0);
        if (r <= 0) break;

        int start = 0;
        if (header) {
            for (int i = 0; i < r; i++) {
                if (buf[i] == delim[hdr_pos]) {
                    hdr_pos++;
                    if (hdr_pos == 4) {
                        header = 0;
                        start = i + 1;
                        break;
                    }
                } else {
                    hdr_pos = (buf[i] == '\r') ? 1 : 0;
                }
            }
            if (header) continue;
        }
        fwrite(buf + start, 1, r - start, f);
    }
    fclose(f);
    close(s);
    return 0;
}

// ------------------------------------------------------------
// Převod UTF-8 -> ISO-8859-2
// ------------------------------------------------------------
void utf8_to_iso8859_2(const char *in, char *out, size_t out_size)
{
    char *input_ptr = (char*)in;
    size_t input_size = strlen(in);
    char *output_ptr = out;
    size_t output_left = out_size - 1;

    iconv_t conv = iconv_open("ISO-8859-2", "UTF-8");
    if (conv == (iconv_t)-1) { perror("iconv_open"); out[0] = 0; return; }

    iconv(conv, &input_ptr, &input_size, &output_ptr, &output_left);
    *output_ptr = 0;
    iconv_close(conv);
}
// ------------------------------------------------------------
// Funkce pro čekání s přerušením stiskem klávesy (POLL)
// ------------------------------------------------------------
// ------------------------------------------------------------
// ------------------------------------------------------------
// ZJISTÍ, zda byla stisknuta jakákoliv klávesa (neblokující)
// KONTROLUJE POUZE event0
// ------------------------------------------------------------
int check_for_any_button()
{
    const char *EV_PATH = "/dev/input/event0";
    struct input_event ev;
    int exit_requested = 0;
    
    // Otevřeme event0 v NEBLOKUJÍCÍM režimu
    int fd = open(EV_PATH, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return 0; // Pokud se nepodaří otevřít, není co kontrolovat
    
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    
    // Nečekáme, jen ověříme okamžitě (timeout = 0)
    int ret = poll(&pfd, 1, 0);

    if (ret > 0 && (pfd.revents & POLLIN)) {
        // Čteme všechny dostupné eventy
        while(read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
            // Typ klávesy a stisk (value==1) - jakákoliv klávesa kromě 0
            if(ev.type == EV_KEY && ev.value == 1 && ev.code != 0) {
                printf("[INFO] Zaznamenán stisk klávesy na (event0, code: %d). Ukončuji.\n", ev.code); FL();
                exit_requested = 1;
                break;
            }
        }
    }
    
    close(fd);
    return exit_requested;
}

// ------------------------------------------------------------
// Funkce pro čekání s přerušením stiskem klávesy (POLL)
// KONTROLUJE POUZE event0
// ------------------------------------------------------------
int poll_wait_for_key(int timeout_ms)
{
    const char *EV_PATH = "/dev/input/event0";
    
    // 1. Otevřeme event0 v blokujícím režimu
    int fd = open(EV_PATH, O_RDONLY);
    if (fd < 0) {
        // Pokud se nepodaří otevřít, použijeme sleep jako zálohu
        usleep(timeout_ms * 1000);
        return 0;
    }

    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;

    // 2. Čekáme na vstup (poll)
    int ret = poll(&pfd, 1, timeout_ms);
    int key_pressed = 0;
    
    if (ret > 0 && (pfd.revents & POLLIN)) {
        struct input_event ev;
        // Bylo čteno, spotřebujeme event
        while(read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
            if(ev.type == EV_KEY && ev.value == 1 && ev.code != 0) {
                key_pressed = 1;
                printf("[INFO] Zaznamenán stisk klávesy (event0, code: %d) během čekání. Ukončuji.\n", ev.code); FL();
                // Není potřeba číst dál, klávesa stisknuta
                break; 
            }
        }
    }

    // 3. Uklid
    close(fd);
    
    return key_pressed;
}

// ------------------------------------------------------------
// Parsování RSS – plní globální strukturu
// ------------------------------------------------------------
void parse_rss_titles(const char *file)
{
    FILE *f = fopen(file, "r");
    if (!f) { perror("fopen RSS"); return; }

    char line[4096];
    char temp_title_utf8[MAX_LEN * 2] = {0};
    char temp_desc_utf8[MAX_LEN * 2] = {0};
    g_item_count = 0;
    int current_item_index = -1;

    while (fgets(line, sizeof(line), f)) {
        char *t = strstr(line, "<title>");
        char *te = strstr(line, "</title>");
        char *d = strstr(line, "<description>");
        char *de = strstr(line, "</description>");
        
        if (t && te) {
            t += 7; *te = 0;
            current_item_index++;
            
            if (current_item_index > 0 && g_item_count < MAX_ITEMS) {
                strncpy(temp_title_utf8, t, sizeof(temp_title_utf8) - 1);
            }
        }
        
        if (d && de) {
            d += 13; *de = 0;
            
            if (current_item_index > 0 && g_item_count < MAX_ITEMS) {
                strncpy(temp_desc_utf8, d, sizeof(temp_desc_utf8) - 1);
                
                utf8_to_iso8859_2(temp_title_utf8, g_items[g_item_count].title, MAX_LEN);
                utf8_to_iso8859_2(temp_desc_utf8, g_items[g_item_count].description, MAX_LEN);
                g_item_count++;
            }
        }
    }
    
    fclose(f);
    printf("[INFO] Naparsováno a uloženo položek: %d\n", g_item_count); FL();
}

// ------------------------------------------------------------
// ZJISTÍ, zda byla stisknuta klávesa 'q'
// ------------------------------------------------------------
int check_for_exit_button()
{
    const char *evs[] = {"/dev/input/event0","/dev/input/event1","/dev/input/event2","/dev/input/event3"};
    int fds[4];
    struct input_event ev;
    int exit_requested = 0;

    for(int i=0;i<4;i++) fds[i]=open(evs[i],O_RDONLY|O_NONBLOCK);

    for(int i=0;i<4;i++)
    {
        if(fds[i]<0) continue;
        
        while(read(fds[i], &ev, sizeof(ev)) == sizeof(ev))
        {
            if(ev.type==EV_KEY && ev.value==1 && ev.code == KEY_Q)
            {
                printf("[INFO] Klávesa 'q' stisknuta. Ukončuji.\n"); FL();
                exit_requested = 1;
                break;
            }
        }
        close(fds[i]);
    }
    
    return exit_requested;
}

// ------------------------------------------------------------
// FUNKCE PRO POSUN OBSAHU DISPLEJE NAHORU (v X-směru na rotovaném 270° displeji)
// ------------------------------------------------------------
void scroll_content_up(int shift_x) {
/**
 * Posune celý obsah framebufferu doprava o zadaný počet pixelů (shift_x).
 * Nově odkrytý levý okraj se vyplní černou barvou (0x0000).
 * Pracuje s 16-bitovým RGB 565 formátem.
 */

    if (fbfd < 0 || !fb_ptr || shift_x <= 0) return;

    // Sirka jednoho pixelu: 2 bajty (RGB 565)
    const size_t pixel_bytes = 2; 
    
    // Delka jednoho radku v bajtech (finfo.line_length)
    size_t line_length = finfo.line_length; 
    
    // Celkova velikost pameti FB v bajtech
    size_t total_fb_size = (size_t)vinfo.yres * line_length;
    
    // Pocet bajtu, o kolik se posunujeme
    size_t shift_bytes = (size_t)shift_x * pixel_bytes;

    // Kolik bajtu se efektivne kopiruje
    size_t copy_bytes = total_fb_size - shift_bytes;

    unsigned char *ptr_byte = (unsigned char *)fb_ptr;

    // 1. Posun dat doprava (Memmove)
    // ZDROJ: Zacatek FB (ptr_byte)
    unsigned char *src = ptr_byte; 
    // CIL: Posunuty o shift_bytes doprava
    unsigned char *dest = ptr_byte + shift_bytes; 

    // memmove bezpecne presune data, protoze CIL je vetsi nez ZDROJ.
    memmove(dest, src, copy_bytes);

    // 2. Vymazání nově odkrytého levého okraje - MUSÍ BÝT VE SMYČCE
    
    // Vymazáváme 'shift_bytes' na začátku každého řádku.
    unsigned char *current_line_ptr = ptr_byte;
   
    for (int ly = 0; ly < vinfo.yres; ly++) {
        // Vymažeme 'shift_bytes' (nově odkrytý okraj) na začátku aktuálního řádku.
        memset(current_line_ptr, 0x00, shift_bytes);
        
        // Přesun na začátek dalšího řádku (o line_length bajtů)
        current_line_ptr += line_length;
    }
 }

// ------------------------------------------------------------
// Skrolovací logika s čekáním (POUŽÍVÁ draw_text_rot270)
// ------------------------------------------------------------
void start_scrolling(void)
{
    const int X_START = vinfo.xres - LINE_WIDTH;
    const int Y_START = 10;                     

    int max_rows = vinfo.xres / LINE_WIDTH;
    const int ITEM_ROWS = 3; 
    int items_per_screen = max_rows / ITEM_ROWS;

    if (items_per_screen < 1) items_per_screen = 1;

    int total_steps = (g_item_count + items_per_screen - 1) / items_per_screen;
    
    const int EXIT_Y_POS = vinfo.yres - (FONT_WIDTH * FONT_SIZE) - 10; 

    for (int step = 0; step < total_steps; step++) {
        
        if (check_for_exit_button()) return;
        
        fb_clear(0x0000);
        
        int start_index = step * items_per_screen;
        int x_current = X_START; 
        int y_current = Y_START;

        // Vykreslení aktuální "stránky"
        for (int i = start_index; i < g_item_count && i < start_index + items_per_screen; i++) {
            
           
            // 1. Vykresli TITULEK (žlutě) - POUŽITO draw_text_rot270
            // Rotovaný text potřebuje pro posun v Y ose (délka řádku) délku textu * šířka fontu (FONT_WIDTH)
            draw_text_rot270(fb_ptr, g_items[i].title, x_current, y_current, COLOR_YELLOW, FONT_SIZE);
            y_current += 10+  (strlen(g_items[i].title)/40*8); // Posunout Y o délku textu + mezera
            

            // 2. Vykresli POPIS (bíle) - POUŽITO draw_text_rot270
            draw_text_rot270(fb_ptr, g_items[i].description, x_current, y_current, COLOR_WHITE, FONT_SIZE);
            y_current += 10+  (strlen(g_items[i].description)/40*8); // Posunout Y o délku textu + mezera
            

            // 3. Posun na další řádek (posun X, reset Y)
          //  y_current += LINE_WIDTH; // Posunout "dolů" (tj. zmenšit X)
//            y_current = Y_START;     // Resetovat Y pro nový sloupec/řádek

	// Čekání 2 sekundy (požadovaný scroll stop)            
             printf("[DEBUG] krok %d / %d  \n", y_current,EXIT_Y_POS ); FL();
             
        if  (y_current>=340 ) { scroll_content_up(70); y_current -= 70;
             sleep(1);   printf("[DEBUG] posun %d / %d\n", y_current,i ); FL();}     
    
        if (poll_wait_for_key(2000)) return;
        }

        printf("[DEBUG] Zobrazuji ukonceni krok %d / %d\n", step + 1, total_steps); FL();

        
    }
}

// ------------------------------------------------------------
void _init(void)
{
    printf("==================================\n"); FL();
    printf("[START] RSS přes PROXY a SKROLOVÁNÍ (ROT270)\n"); FL();
    printf("==================================\n"); FL();

    if (fb_init() != 0) return;
    fb_clear(0x0000);

    // Stahování - POUŽITO draw_text_rot270
    draw_text_rot270(fb_ptr, "Stahuji RSS pres proxy...", vinfo.xres - LINE_WIDTH, 10, COLOR_YELLOW, FONT_SIZE);
    int ok = download_rss_via_proxy(RSS_URL, "/tmp/rss.xml");

    if (ok != 0) {
        draw_text_rot270(fb_ptr, "CHYBA proxy nebo stahovani!", vinfo.xres - (2 * LINE_WIDTH), 10, COLOR_RED, FONT_SIZE);
        sleep(5);
        return;
    }

    // Parsing - POUŽITO draw_text_rot270
    draw_text_rot270(fb_ptr, "RSS OK – parsuje se...", vinfo.xres - (2 * LINE_WIDTH), 10, COLOR_GREEN, FONT_SIZE);
    parse_rss_titles("/tmp/rss.xml");
    
    // Spuštění skrolování
    if (g_item_count > 0) {
        printf("[INFO] Spouštím skrolování...\n"); FL();
        start_scrolling();
    } else {
        draw_text_rot270(fb_ptr, "CHYBA: Nenalezeny zadne RSS polozky.", vinfo.xres - (3 * LINE_WIDTH), 10, COLOR_RED, FONT_SIZE);
        sleep(5);
    }
    
    printf("[OK] Ukončuji program.\n"); FL();
}

int main() {
    _init();
    
    // Uklid
    if (fbfd >= 0) {
        munmap(fb_ptr, finfo.line_length * vinfo.yres);
        close(fbfd);
    }
    
    return 0;
}
