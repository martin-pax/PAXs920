#define _GNU_SOURCE
// https_get.c - prime stazeni http:// i https:// z PAXu (mbedTLS 4, bez proxy)
// Pouziti: int r = web_get(url, "/tmp/out", err, sizeof err);  0 = OK (soubor = telo odpovedi)
// Umi: presmerovani (301/302/303/307/308, max 5), chunked prenos, Content-Length i konec spojeni.
// Certifikaty se NEOVERUJI (PAX nema aktualni CA a hodiny nemusi byt nastavene) - jen cteni zprav.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>
#include <unistd.h>
#include <sys/time.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>

#include <mbedtls/ssl.h>
#include <mbedtls/error.h>
#include <psa/crypto.h>

#include "puff.h"
#define WG_UA "Mozilla/5.0 (PAX S920; Linux armv6l) RSSreader/2.0"

typedef struct {
    int fd, tls;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
} wg_conn_t;

static int wg_send_cb(void *ctx, const unsigned char *buf, size_t len){
    int r = send(*(int *)ctx, buf, len, 0);
    if (r >= 0) return r;
    if (errno == EAGAIN || errno == EWOULDBLOCK) return MBEDTLS_ERR_SSL_WANT_WRITE;
    return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}
static int wg_recv_cb(void *ctx, unsigned char *buf, size_t len){
    int r = recv(*(int *)ctx, buf, len, 0);
    if (r > 0) return r;
    if (r == 0) return MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY;
    if (errno == EAGAIN || errno == EWOULDBLOCK) return MBEDTLS_ERR_SSL_TIMEOUT;   // SO_RCVTIMEO vyprsel
    return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

// Vlastni DNS (A zaznam pres UDP): gethostbyname v tehle .so na PAXu nefunguje (staticky libc bez NSS).
// Server z /etc/resolv.conf, zaloha 8.8.8.8 a 1.1.1.1. Mala cache.
#include <arpa/inet.h>
static int wg_dns_server(int idx, struct in_addr *out){
    int n = 0;
    FILE *f = fopen("/etc/resolv.conf", "r");
    if (f){
        char l[128];
        while (fgets(l, sizeof l, f)){
            char ip[64];
            if (sscanf(l, " nameserver %63s", ip) == 1 && inet_pton(AF_INET, ip, out) == 1){ if (n++ == idx){ fclose(f); return 1; } }
        }
        fclose(f);
    }
    const char *fb[2] = { "8.8.8.8", "1.1.1.1" };
    if (idx - n >= 0 && idx - n < 2){ inet_pton(AF_INET, fb[idx - n], out); return 1; }
    return 0;
}
static int wg_dns_query(struct in_addr srv, const char *host, struct in_addr *res){
    unsigned char q[512], a[1024]; int n = 0;
    unsigned short id = (unsigned short)(getpid() ^ (long)time(NULL));
    q[n++] = id >> 8; q[n++] = id; q[n++] = 1; q[n++] = 0;             // RD
    q[n++] = 0; q[n++] = 1; memset(q + n, 0, 6); n += 6;                // 1 dotaz
    const char *h = host;
    while (*h){
        const char *d = strchr(h, '.'); int l = d ? (int)(d - h) : (int)strlen(h);
        if (l <= 0 || l > 63 || n + l + 6 > (int)sizeof q) return -1;
        q[n++] = l; memcpy(q + n, h, l); n += l; h += l; if (*h == '.') h++;
    }
    q[n++] = 0; q[n++] = 0; q[n++] = 1; q[n++] = 0; q[n++] = 1;         // A, IN
    int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) return -1;
    struct timeval to = { 2, 0 }; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa); sa.sin_family = AF_INET; sa.sin_port = htons(53); sa.sin_addr = srv;
    int got = -1;
    for (int tr = 0; tr < 2 && got < 0; tr++){
        sendto(s, q, n, 0, (struct sockaddr *)&sa, sizeof sa);
        int r = recv(s, a, sizeof a, 0);
        if (r < 12 || a[0] != q[0] || a[1] != q[1]) continue;
        int an = (a[6] << 8) | a[7], p = 12;
        int qd = (a[4] << 8) | a[5];
        for (int i = 0; i < qd && p < r; i++){ while (p < r && a[p]){ if ((a[p] & 0xC0) == 0xC0){ p++; break; } p += a[p] + 1; } p += 5; }
        for (int i = 0; i < an && p + 10 <= r; i++){
            if ((a[p] & 0xC0) == 0xC0) p += 2; else { while (p < r && a[p]) p += a[p] + 1; p++; }
            int type = (a[p] << 8) | a[p + 1], rdl = (a[p + 8] << 8) | a[p + 9]; p += 10;
            if (type == 1 && rdl == 4 && p + 4 <= r){ memcpy(res, a + p, 4); got = 0; break; }
            p += rdl;
        }
        if (got < 0 && r >= 12) break;                                  // odpoved bez A
    }
    close(s);
    return got;
}
// zalozni adresy (napr. z konfigurace aplikace), pouziji se az kdyz DNS selze
static struct { char h[64]; struct in_addr a; } wg_fb_hosts[8]; static int wg_fb_n;
void web_dns_fallback(const char *host, const char *ip){
    if (wg_fb_n >= 8) return;
    if (inet_pton(AF_INET, ip, &wg_fb_hosts[wg_fb_n].a) != 1) return;
    snprintf(wg_fb_hosts[wg_fb_n].h, sizeof wg_fb_hosts[0].h, "%s", host); wg_fb_n++;
}
char web_dns_log[160];             // posledni prubeh DNS (pro ladeni)
static int wg_resolve_host(const char *host, struct in_addr *out){
    static struct { char h[128]; struct in_addr a; } cache[16]; static int cn = 0;
    if (inet_pton(AF_INET, host, out) == 1) return 0;
    for (int i = 0; i < cn; i++) if (!strcmp(cache[i].h, host)){ *out = cache[i].a; return 0; }
    struct in_addr srv; int lo = 0;
    web_dns_log[0] = 0;
    for (int i = 0; wg_dns_server(i, &srv); i++){
        int q = wg_dns_query(srv, host, out);
        if (lo < (int)sizeof web_dns_log - 24) lo += snprintf(web_dns_log + lo, sizeof web_dns_log - lo, "%s:%s ", inet_ntoa(srv), q ? "x" : "ok");
        if (q == 0){
            int k = cn < 16 ? cn++ : 0; snprintf(cache[k].h, sizeof cache[k].h, "%s", host); cache[k].a = *out;
            return 0;
        }
    }
    for (int i = 0; i < wg_fb_n; i++) if (!strcmp(wg_fb_hosts[i].h, host)){ *out = wg_fb_hosts[i].a; return 0; }
    struct hostent *h = gethostbyname(host);                           // posledni pokus
    if (h){ memcpy(out, h->h_addr, 4); return 0; }
    return -1;
}

static int wg_tcp(const char *host, int port){
    struct in_addr ia;
    if (wg_resolve_host(host, &ia)) return -2;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct timeval to = { 15, 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof to);
    struct sockaddr_in a; memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons(port);
    a.sin_addr = ia;
    if (connect(s, (struct sockaddr *)&a, sizeof a) < 0){ close(s); return -1; }
    return s;
}

static void wg_close(wg_conn_t *c){
    if (c->tls){ mbedtls_ssl_close_notify(&c->ssl); mbedtls_ssl_free(&c->ssl); mbedtls_ssl_config_free(&c->conf); }
    if (c->fd >= 0) close(c->fd);
    c->fd = -1; c->tls = 0;
}

void (*web_trace)(const char *step) = 0;     // ladeni: volano v jednotlivych krocich spojeni
#define WT(x) do { if (web_trace) web_trace(x); } while (0)
static int wg_open(wg_conn_t *c, const char *host, int port, int tls, char *err, int errlen){
    memset(c, 0, sizeof *c); c->fd = -1;
    WT("tcp");
    c->fd = wg_tcp(host, port);
    WT("tcp done");
    if (c->fd == -2){ snprintf(err, errlen, "DNS %s", host); c->fd = -1; return -1; }
    if (c->fd < 0){ snprintf(err, errlen, "connect %s:%d errno %d", host, port, errno); return -1; }
    if (!tls) return 0;
    static int psa_ok = 0;
    if (!psa_ok){
        WT("psa init");
        if (psa_crypto_init() != PSA_SUCCESS){ snprintf(err, errlen, "TLS init"); wg_close(c); return -1; }
        psa_ok = 1;
    }
    c->tls = 1;
    mbedtls_ssl_init(&c->ssl);
    mbedtls_ssl_config_init(&c->conf);
    int r;
    if ((r = mbedtls_ssl_config_defaults(&c->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                         MBEDTLS_SSL_PRESET_DEFAULT)) != 0 ||
        (mbedtls_ssl_conf_authmode(&c->conf, MBEDTLS_SSL_VERIFY_NONE), 0) ||
        (r = mbedtls_ssl_setup(&c->ssl, &c->conf)) != 0 ||
        (r = mbedtls_ssl_set_hostname(&c->ssl, host)) != 0){
        snprintf(err, errlen, "TLS setup -0x%04x", -r); wg_close(c); return -1;
    }
    mbedtls_ssl_set_bio(&c->ssl, &c->fd, wg_send_cb, wg_recv_cb, NULL);
    WT("handshake");
    while ((r = mbedtls_ssl_handshake(&c->ssl)) != 0){
        if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE){
            snprintf(err, errlen, "TLS handshake -0x%04x", -r); wg_close(c); return -1;
        }
    }
    WT("handshake done");
    return 0;
}

static int wg_write(wg_conn_t *c, const char *b, int n){
    int done = 0;
    while (done < n){
        int r = c->tls ? mbedtls_ssl_write(&c->ssl, (const unsigned char *)b + done, n - done)
                       : (int)send(c->fd, b + done, n - done, 0);
        if (c->tls && (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)) continue;
        if (r <= 0) return -1;
        done += r;
    }
    return done;
}
// 0 = konec spojeni, <0 chyba
static int wg_read(wg_conn_t *c, char *b, int n){
    for (;;){
        int r = c->tls ? mbedtls_ssl_read(&c->ssl, (unsigned char *)b, n) : (int)recv(c->fd, b, n, 0);
        if (!c->tls) return r < 0 ? -1 : r;
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
        if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;     // TLS 1.3
#endif
        if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == 0) return 0;
        return r < 0 ? -1 : r;
    }
}

// buffered reader nad spojenim (hlavicky po radcich, chunked)
typedef struct { wg_conn_t *c; char buf[4096]; int pos, len, eof; } wg_rd_t;
static int wg_getc(wg_rd_t *r){
    if (r->pos >= r->len){
        if (r->eof) return -1;
        int n = wg_read(r->c, r->buf, sizeof r->buf);
        if (n <= 0){ r->eof = 1; return -1; }
        r->pos = 0; r->len = n;
    }
    return (unsigned char)r->buf[r->pos++];
}
static int wg_line(wg_rd_t *r, char *out, int max){
    int n = 0, ch;
    while ((ch = wg_getc(r)) >= 0){
        if (ch == '\n') break;
        if (ch != '\r' && n < max - 1) out[n++] = ch;
    }
    out[n] = 0;
    return (ch < 0 && n == 0) ? -1 : n;
}

static int wg_parse_url(const char *url, int *tls, char *host, int hl, int *port, char *path, int pl){
    const char *p = url;
    if (!strncasecmp(p, "https://", 8)){ *tls = 1; *port = 443; p += 8; }
    else if (!strncasecmp(p, "http://", 7)){ *tls = 0; *port = 80; p += 7; }
    else return -1;
    int n = 0;
    while (*p && *p != '/' && *p != ':' && *p != '?' && n < hl - 1) host[n++] = *p++;
    host[n] = 0;
    if (*p == ':'){ *port = atoi(p + 1); while (*p && *p != '/' && *p != '?') p++; }
    if (*p == '?') snprintf(path, pl, "/%s", p); else snprintf(path, pl, "%s", *p ? p : "/");
    char *frag = strchr(path, '#'); if (frag) *frag = 0;          // kotva (#...) se serveru neposila
    return host[0] ? 0 : -1;
}

// relativni Location -> absolutni URL
static void wg_resolve(const char *base, const char *loc, char *out, int ol){
    if (!strncasecmp(loc, "http://", 7) || !strncasecmp(loc, "https://", 8)){ snprintf(out, ol, "%s", loc); return; }
    const char *s = strstr(base, "://"); s = s ? s + 3 : base;
    if (!strncmp(loc, "//", 2)){ int sl = s - base - 2; snprintf(out, ol, "%.*s%s", sl, base, loc); return; }
    const char *slash = strchr(s, '/');
    int hostend = slash ? (int)(slash - base) : (int)strlen(base);
    if (loc[0] == '/'){ snprintf(out, ol, "%.*s%s", hostend, base, loc); return; }
    const char *last = strrchr(base + hostend, '/');
    int keep = last ? (int)(last - base) + 1 : hostend;
    snprintf(out, ol, "%.*s%s%s", keep, base, last ? "" : "/", loc);
}

// konecna adresa po presmerovani (pro skladani relativnich odkazu v prohlizeci)
char web_final_url[1024];
char web_content_type[128];     // hlavicka Content-Type posledni odpovedi (charset)
// verejne: relativni odkaz -> absolutni URL
void web_resolve(const char *base, const char *loc, char *out, int ol){
    while (*loc == ' ' || *loc == '\t' || *loc == '\n' || *loc == '\r') loc++;
    char tmp[1024]; wg_resolve(base, loc, tmp, sizeof tmp);
    // ./ a ../ v ceste
    char *p = strstr(tmp, "://"); p = p ? strchr(p + 3, '/') : NULL;
    if (p){
        char *q;
        while ((q = strstr(p, "/./"))) memmove(q, q + 2, strlen(q + 2) + 1);
        while ((q = strstr(p, "/../"))){
            char *b = q; while (b > p && *(b - 1) != '/') b--;
            if (b > p) b--; else { memmove(q, q + 3, strlen(q + 3) + 1); continue; }
            while (b > p && *b != '/') b--;
            memmove(b, q + 3, strlen(q + 3) + 1);
        }
    }
    char *h = strchr(tmp, '#'); if (h) *h = 0;          // kotva se nestahuje
    snprintf(out, ol, "%s", tmp);
}

// telo v gzip (nebo zlib) -> rozbalit na miste (servery obcas posilaji gzip i bez Accept-Encoding)
static int wg_gunzip_file(const char *path){
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 18 || n > 16 * 1024 * 1024){ fclose(f); return -1; }
    unsigned char *in = malloc(n); if (!in){ fclose(f); return -1; }
    if (fread(in, 1, n, f) != (size_t)n){ fclose(f); free(in); return -1; }
    fclose(f);
    long p = 0; unsigned long outlen;
    if (in[0] == 0x1f && in[1] == 0x8b){                       // gzip hlavicka
        int flg = in[3]; p = 10;
        if (flg & 4){ p += 2 + (in[p] | (in[p + 1] << 8)); }
        if (flg & 8){ while (p < n && in[p]) p++; p++; }
        if (flg & 16){ while (p < n && in[p]) p++; p++; }
        if (flg & 2) p += 2;
        outlen = in[n - 4] | (in[n - 3] << 8) | (in[n - 2] << 16) | ((unsigned long)in[n - 1] << 24);
    } else if ((in[0] & 0x0f) == 8 && ((in[0] << 8) | in[1]) % 31 == 0){   // zlib
        p = 2; outlen = n * 12;
    } else { free(in); return 1; }                              // neni komprimovane
    if (outlen > 32 * 1024 * 1024){ free(in); return -1; }
    unsigned char *out = malloc(outlen + 1);
    if (!out){ free(in); return -1; }
    unsigned long srclen = n - p;
    int r = puff(out, &outlen, in + p, &srclen);
    free(in);
    if (r){ free(out); printf("[HTTP] gunzip chyba %d\n", r); return -1; }
    f = fopen(path, "wb"); if (f){ fwrite(out, 1, outlen, f); fclose(f); }
    free(out);
    printf("[HTTP] gunzip %ld -> %lu B\n", n, outlen); fflush(stdout);
    return 0;
}

// volitelne (pro WIFI update): prubeh stahovani a vypnuti automatickeho gunzipu
void (*web_progress)(long got, long total) = 0;
int web_no_gunzip = 0;
int web_strict_len = 0;          // 1 = chyba, kdyz telo nesedi s Content-Length
const char *web_extra_hdr = 0;   // pridane hlavicky, kazda zakoncena \r\n (napr. "Range: bytes=0-99\r\n")
int web_status = 0;               // posledni HTTP status
long web_range_total = -1;        // celkova velikost z Content-Range (odpoved 206)
volatile int web_abort = 0;      // 1 = prerusit probihajici stahovani (napr. cervene X ve WIFI updatu)

int web_get(const char *url0, const char *outfile, char *err, int errlen)
{
    char url[1024]; snprintf(url, sizeof url, "%s", url0);
    err[0] = 0;
    for (int hop = 0; hop < 6; hop++){
        int tls, port; char host[256], path[1024];
        if (wg_parse_url(url, &tls, host, sizeof host, &port, path, sizeof path)){ snprintf(err, errlen, "bad URL"); return -1; }
        wg_conn_t c;
        if (wg_open(&c, host, port, tls, err, errlen)) return -1;
        char req[1600];
        int rl = snprintf(req, sizeof req,
            "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: " WG_UA "\r\n"
            "Accept: */*\r\nAccept-Encoding: identity\r\n%sConnection: close\r\n\r\n", path, host, web_extra_hdr ? web_extra_hdr : "");
        if (wg_write(&c, req, rl) < 0){ snprintf(err, errlen, "send"); wg_close(&c); return -1; }

        WT("request sent");
        static wg_rd_t rd; memset(&rd, 0, sizeof rd); rd.c = &c;
        char line[1024];
        if (wg_line(&rd, line, sizeof line) < 0){ snprintf(err, errlen, "no response"); wg_close(&c); return -1; }
        int status = 0; sscanf(line, "HTTP/%*s %d", &status); web_status = status; web_range_total = -1;
        long clen = -1; int chunked = 0, gz = 0; char loc[1024] = "";
        while (wg_line(&rd, line, sizeof line) > 0){
            if (!strncasecmp(line, "Content-Length:", 15)) clen = atol(line + 15);
            else if (!strncasecmp(line, "Content-Encoding:", 17) && (strcasestr(line, "gzip") || strcasestr(line, "deflate"))) gz = 1;
            else if (!strncasecmp(line, "Content-Type:", 13)) snprintf(web_content_type, sizeof web_content_type, "%s", line + 13);
            else if (!strncasecmp(line, "Transfer-Encoding:", 18) && strcasestr(line, "chunked")) chunked = 1;
            else if (!strncasecmp(line, "Content-Range:", 14)){ char *sl = strrchr(line, '/'); if (sl && sl[1] != '*') web_range_total = atol(sl + 1); }
            else if (!strncasecmp(line, "Location:", 9)){ char *v = line + 9; while (*v == ' ') v++; snprintf(loc, sizeof loc, "%s", v); }
        }
        if (status >= 300 && status < 400 && loc[0]){
            wg_close(&c);
            char nu[1024]; wg_resolve(url, loc, nu, sizeof nu);
            printf("[HTTP] %d -> %s\n", status, nu); fflush(stdout);
            snprintf(url, sizeof url, "%s", nu);
            continue;
        }
        if (status != 200 && status != 206){ snprintf(err, errlen, "HTTP %d", status); wg_close(&c); return -1; }

        FILE *f = fopen(outfile, "wb");
        if (!f){ snprintf(err, errlen, "fopen"); wg_close(&c); return -1; }
        long total = 0;
        if (chunked){
            for (;;){
                if (wg_line(&rd, line, sizeof line) < 0) break;
                long n = strtol(line, NULL, 16);
                if (n <= 0) break;
                for (long i = 0; i < n; i++){ int ch = wg_getc(&rd); if (ch < 0) break; fputc(ch, f); total++; }
                wg_line(&rd, line, sizeof line);              // CRLF za chunkem
            }
        } else {
            if (rd.pos < rd.len){ fwrite(rd.buf + rd.pos, 1, rd.len - rd.pos, f); total += rd.len - rd.pos; rd.pos = rd.len; }
            char b[4096]; int n;
            while (!web_abort && (clen < 0 || total < clen) && (n = wg_read(&c, b, sizeof b)) > 0){ fwrite(b, 1, n, f); total += n; if (web_progress) web_progress(total, clen); }
            if (web_abort){ fclose(f); wg_close(&c); snprintf(err, errlen, "preruseno"); return -1; }
        }
        int werr = ferror(f);
        fclose(f);
        wg_close(&c);
        if (werr){ snprintf(err, errlen, "zapis"); return -1; }
        if (web_strict_len && !chunked && clen >= 0 && total != clen){ snprintf(err, errlen, "neuplne %ld/%ld", total, clen); return -1; }
        if (total > 2 && !web_no_gunzip){                                         // gzip / zlib i bez hlavicky Content-Encoding
            FILE *g = fopen(outfile, "rb"); unsigned char m[2] = {0, 0};
            if (g){ if (fread(m, 1, 2, g) != 2) m[0] = 0; fclose(g); }
            if ((m[0] == 0x1f && m[1] == 0x8b) || gz){
                if (wg_gunzip_file(outfile) < 0){ snprintf(err, errlen, "gzip"); return -1; }
            }
        }
        printf("[HTTP] %s: %ld B (%s)\n", url, total, tls ? "https" : "http"); fflush(stdout);
        snprintf(web_final_url, sizeof web_final_url, "%s", url);
        if (total <= 0 && !(web_strict_len && clen == 0)){ snprintf(err, errlen, "empty"); return -1; }   // prazdny soubor (Content-Length: 0) je v poradku pro WIFI update
        return 0;
    }
    snprintf(err, errlen, "too many redirects");
    return -1;
}

// ======================= streamovani (internetove radio) =======================
// web_stream_open(url, extra_hdr): presmerovani, odpoved "HTTP/1.x 200" i "ICY 200 OK", chunked prenos.
// Hlavicky icy-metaint / icy-name do web_stream_t. Cteni po kouscich: web_stream_read (0 = konec, <0 chyba).
struct web_stream {
    wg_conn_t c;
    wg_rd_t rd;
    int chunked; long chunk_left;
    int icy_metaint;
    char icy_name[96];
    char content_type[64];
};
typedef struct web_stream web_stream_t;
web_stream_t *web_stream_open(const char *url0, const char *extra_hdr, char *err, int errlen){
    char url[1024]; snprintf(url, sizeof url, "%s", url0);
    err[0] = 0;
    for (int hop = 0; hop < 6; hop++){
        int tls, port; char host[256], path[1024];
        if (wg_parse_url(url, &tls, host, sizeof host, &port, path, sizeof path)){ snprintf(err, errlen, "bad URL"); return NULL; }
        web_stream_t *s = calloc(1, sizeof *s);
        if (!s){ snprintf(err, errlen, "malloc"); return NULL; }
        if (wg_open(&s->c, host, port, tls, err, errlen)){ free(s); return NULL; }
        char req[1700];
        int rl = snprintf(req, sizeof req,
            "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: " WG_UA "\r\n"
            "Accept: */*\r\nAccept-Encoding: identity\r\n%sConnection: close\r\n\r\n", path, host, extra_hdr ? extra_hdr : "");
        if (wg_write(&s->c, req, rl) < 0){ snprintf(err, errlen, "send"); wg_close(&s->c); free(s); return NULL; }
        s->rd.c = &s->c;
        char line[1024];
        if (wg_line(&s->rd, line, sizeof line) < 0){ snprintf(err, errlen, "no response"); wg_close(&s->c); free(s); return NULL; }
        int status = 0;
        if (sscanf(line, "HTTP/%*s %d", &status) != 1) sscanf(line, "ICY %d", &status);
        web_status = status;
        char loc[1024] = "";
        while (wg_line(&s->rd, line, sizeof line) > 0){
            if (!strncasecmp(line, "Transfer-Encoding:", 18) && strcasestr(line, "chunked")) s->chunked = 1;
            else if (!strncasecmp(line, "icy-metaint:", 12)) s->icy_metaint = atoi(line + 12);
            else if (!strncasecmp(line, "icy-name:", 9)){ char *v = line + 9; while (*v == ' ') v++; snprintf(s->icy_name, sizeof s->icy_name, "%s", v); }
            else if (!strncasecmp(line, "Content-Type:", 13)){ char *v = line + 13; while (*v == ' ') v++; snprintf(s->content_type, sizeof s->content_type, "%s", v); }
            else if (!strncasecmp(line, "Location:", 9)){ char *v = line + 9; while (*v == ' ') v++; snprintf(loc, sizeof loc, "%s", v); }
        }
        if (status >= 300 && status < 400 && loc[0]){
            wg_close(&s->c); free(s);
            char nu[1024]; wg_resolve(url, loc, nu, sizeof nu);
            printf("[STREAM] %d -> %s\n", status, nu); fflush(stdout);
            snprintf(url, sizeof url, "%s", nu);
            continue;
        }
        if (status != 200){ snprintf(err, errlen, "HTTP %d", status); wg_close(&s->c); free(s); return NULL; }
        snprintf(web_final_url, sizeof web_final_url, "%s", url);
        return s;
    }
    snprintf(err, errlen, "too many redirects");
    return NULL;
}
static int ws_raw(web_stream_t *s, char *b, int n){
    if (s->rd.pos < s->rd.len){
        int k = s->rd.len - s->rd.pos; if (k > n) k = n;
        memcpy(b, s->rd.buf + s->rd.pos, k); s->rd.pos += k; return k;
    }
    if (s->rd.eof) return 0;
    return wg_read(&s->c, b, n);
}
int web_stream_read(web_stream_t *s, char *b, int n){
    if (!s->chunked) return ws_raw(s, b, n);
    if (s->chunk_left == 0){
        char line[64];
        if (s->rd.pos >= s->rd.len && !s->rd.eof){ int r = wg_read(&s->c, s->rd.buf, sizeof s->rd.buf); if (r <= 0) return r; s->rd.pos = 0; s->rd.len = r; }
        if (wg_line(&s->rd, line, sizeof line) < 0) return 0;
        if (!line[0] && wg_line(&s->rd, line, sizeof line) < 0) return 0;     // CRLF za predchozim kouskem
        s->chunk_left = strtol(line, NULL, 16);
        if (s->chunk_left <= 0) return 0;
    }
    if (n > s->chunk_left) n = (int)s->chunk_left;
    int r = ws_raw(s, b, n);
    if (r > 0) s->chunk_left -= r;
    return r;
}
int web_stream_metaint(web_stream_t *s){ return s->icy_metaint; }
const char *web_stream_name(web_stream_t *s){ return s->icy_name; }
void web_stream_close(web_stream_t *s){ if (!s) return; wg_close(&s->c); free(s); }
