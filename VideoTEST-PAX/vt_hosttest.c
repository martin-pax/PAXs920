// host test: gcc -O2 -DVT_HOSTTEST vt_hosttest.c videotest.c -o vt_host -lm
//   ./vt_host <soubor.ts|soubor.mpg|ct4|flix:sintel> [sekundy] [out.ppm]     (VT_AUTH=jmeno:heslo pro CT)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
void vt_main(uint16_t *fb, const char *what, int sec);
static uint16_t fb[320*240];
void (*web_trace)(const char *); char web_dns_log[160]; void web_dns_fallback(const char *h, const char *ip){}
const char *web_extra_hdr; int web_status; long web_range_total;
int web_get(const char *url, const char *out, char *err, int errlen){
    char cmd[2048], h[600] = ""; int o = 0;
    if (web_extra_hdr){ const char *p = web_extra_hdr; while (*p){ const char *e = strstr(p, "\r\n"); if (!e) break; o += snprintf(h + o, sizeof h - o, " -H '%.*s'", (int)(e - p), p); p = e + 2; } }
    snprintf(cmd, sizeof cmd, "curl -s -D /tmp/vt_hdr -o '%s' -w '%%{http_code}' %s '%s'", out, h, url);
    FILE *f = popen(cmd, "r"); int st = 0; if (f){ if (fscanf(f, "%d", &st) != 1) st = 0; pclose(f); }
    web_status = st; web_range_total = -1;
    FILE *hf = fopen("/tmp/vt_hdr", "r"); if (hf){ char l[300]; while (fgets(l, sizeof l, hf)) if (!strncasecmp(l, "Content-Range:", 14)){ char *s = strrchr(l, '/'); if (s) web_range_total = atol(s + 1); } fclose(hf); }
    if (st != 200 && st != 206){ snprintf(err, errlen, "HTTP %d", st); return -1; }
    return 0;
}
int main(int c, char **v){
    vt_main(fb, v[1], c > 2 ? atoi(v[2]) : 10);
    FILE *f = fopen(c > 3 ? v[3] : "out.ppm", "wb"); fprintf(f, "P6 320 240 255\n");
    for (int i = 0; i < 320*240; i++){ uint16_t p = fb[i]; fputc((p>>11)<<3, f); fputc(((p>>5)&63)<<2, f); fputc((p&31)<<3, f); }
    fclose(f); return 0;
}
