// rssCesky.c – RSS načítané přes proxy + český font + diagnostika

#define FB_DEV "/dev/fb"
#define PROXY_IP  "90.181.7.141"
#define PROXY_PORT 64080
#define RSS_URL "https://api-web.novinky.cz/v1/timelines/62baab43a1bac57b7436dc07?xml=rss"

#include <stdio.h>
#include <sys/mman.h>
#include <iconv.h>   // <- přidej na začátek souboru s ostatními include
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

// ------------------------------------------------------------
// NAČTI fontCZ.h – používá funkce:
// draw_pixel(), draw_char(), draw_text()
// VŠE JE S POINTEREM NA FRAMEBUFFER
// ------------------------------------------------------------
#include "fontCZ.h"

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
    if (fb_ptr == MAP_FAILED) {
        perror("mmap");
        return -1;
    }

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
// (GET /?url=<RSS_URL>)
// ------------------------------------------------------------
int download_rss_via_proxy(const char *rss_url, const char *outfile)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); return -1; }

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port   = htons(PROXY_PORT);

    if (inet_pton(AF_INET, PROXY_IP, &sa.sin_addr) != 1) {
        perror("inet_pton");
        close(s);
        return -1;
    }

    if (connect(s, (struct sockaddr*)&sa, sizeof(sa)) < 0) {
        perror("connect");
        close(s);
        return -1;
    }

    char req[1024];
    snprintf(req, sizeof(req),
        "GET /?url=%s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "Connection: close\r\n\r\n",
        rss_url, PROXY_IP
    );

    send(s, req, strlen(req), 0);

    FILE *f = fopen(outfile, "wb");
    if (!f) { perror("fopen"); close(s); return -1; }

    // Najdeme konec hlavičky
    char buf[4096];
    int header = 1;
    int hdr_pos = 0;
    const char *delim = "\r\n\r\n";

    while (1) {
        ssize_t r = recv(s, buf, sizeof(buf), 0);
        if (r <= 0) break;

        // odstraň HTTP hlavičku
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
            if (header) continue; // pořád čteme hlavičku
        }

        fwrite(buf + start, 1, r - start, f);
    }

    fclose(f);
    close(s);
    return 0;
}

// ------------------------------------------------------------
// Převod UTF-8 -> ISO-8859-2 pro český font pomocí iconv
// ------------------------------------------------------------
void utf8_to_iso8859_2(const char *in, char *out, size_t out_size)
{
    char *input_ptr = (char*)in;
    size_t input_size = strlen(in);

    char *output_ptr = out;
    size_t output_left = out_size - 1; // necháme místo pro '\0'

    iconv_t conv = iconv_open("ISO-8859-2", "UTF-8");
    if (conv == (iconv_t)-1) {
        perror("iconv_open");
        out[0] = 0;
        return;
    }

    size_t res = iconv(conv, &input_ptr, &input_size, &output_ptr, &output_left);
    if (res == (size_t)-1) {
        perror("iconv");
    }

    *output_ptr = 0; // ukončovací nulový znak
    iconv_close(conv);
}

// ------------------------------------------------------------
// Jednoduché parsování RSS <title>
// Výstup = text se všemi titulky oddělený " | "
// ------------------------------------------------------------
void parse_rss_titles(const char *file, char *out, size_t maxlen)
{
    FILE *f = fopen(file, "r");
    if (!f) {
        snprintf(out, maxlen, "CHYBA: nelze otevrit soubor!");
        return;
    }

    char line[1024];
    out[0] = 0;

    while (fgets(line, sizeof(line), f)) {
        char *t  = strstr(line, "<title>");
        char *te = strstr(line, "</title>");
        if (t && te) {
            t += 7;
            *te = 0;
            strncat(out, t, maxlen - strlen(out) - 3);
            strncat(out, " | ", maxlen - strlen(out) - 1);
        }
    }

    fclose(f);
}

// ------------------------------------------------------------
void _init(void)
{
    printf("[START] RSS přes PROXY\n"); FL();

    if (fb_init() != 0) return;
    fb_clear(0x0000);

    // 1. Stáhni RSS do /tmp/rss.xml
    draw_text_rot270(fb_ptr, "Stahuji RSS pres proxy...", 10, 10, 0xFFE0, 1);

    int ok = download_rss_via_proxy(RSS_URL, "/tmp/rss.xml");

    if (ok != 0) {
        draw_text_rot270(fb_ptr, "CHYBA proxy nebo stahovani!", 10, 40, 0xF800, 1);
        FL();
        sleep(5);
        return;
    }

    draw_text_rot270(fb_ptr, "RSS OK – parsuje se...", 10, 40, 0x07E0, 1);

    // 2. Parsování XML
    char text_utf8[5000];
    parse_rss_titles("/tmp/rss.xml", text_utf8, sizeof(text_utf8));

    // 3. Převod UTF-8 -> ISO-8859-2 pro fontCZ
    char text_cz[5000];
    utf8_to_iso8859_2(text_utf8, text_cz, sizeof(text_cz));

    // 4. Výpis na framebuffer
    fb_clear(0x0000);
    draw_text_rot270(fb_ptr, "RSS informace:", 10, 10, 0xFFFF, 1);
    draw_text_rot270(fb_ptr, text_cz, 10, 50, 0xFFE0, 1);

    printf("[OK] RSS vykresleno\n"); FL();
    
    sleep(10);
}

int main() {
    _init();
    return 0;
}
