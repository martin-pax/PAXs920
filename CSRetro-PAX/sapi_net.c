// sapi_net.c — sitova cast karty DPI-1L pro SAPI-1 v CS retro: spojeni s relay BomberNetu (WebSocket, ws://host/net...)
// v samostatnem procesu (fork). Emulator s nim mluvi radky JSON pres dve roury, nikdy na sit neceka.
// Vlastni DNS (A zaznam pres UDP) jako textCZ/https_get.c: gethostbyname ve statickem libc na PAXu nefunguje.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static int dns_server(int idx, struct in_addr *out){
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
static int dns_query(struct in_addr srv, const char *host, struct in_addr *res){
    unsigned char q[512], a[1024]; int n = 0;
    unsigned short id = (unsigned short)(getpid() ^ (long)time(NULL));
    q[n++] = id >> 8; q[n++] = id; q[n++] = 1; q[n++] = 0;
    q[n++] = 0; q[n++] = 1; memset(q + n, 0, 6); n += 6;
    const char *h = host;
    while (*h){
        const char *d = strchr(h, '.'); int l = d ? (int)(d - h) : (int)strlen(h);
        if (l <= 0 || l > 63 || n + l + 6 > (int)sizeof q) return -1;
        q[n++] = l; memcpy(q + n, h, l); n += l; h += l; if (*h == '.') h++;
    }
    q[n++] = 0; q[n++] = 0; q[n++] = 1; q[n++] = 0; q[n++] = 1;
    int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) return -1;
    struct timeval to = { 2, 0 }; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa); sa.sin_family = AF_INET; sa.sin_port = htons(53); sa.sin_addr = srv;
    int got = -1;
    for (int tr = 0; tr < 2 && got < 0; tr++){
        sendto(s, q, n, 0, (struct sockaddr *)&sa, sizeof sa);
        int r = recv(s, a, sizeof a, 0);
        if (r < 12 || a[0] != q[0] || a[1] != q[1]) continue;
        int an = (a[6] << 8) | a[7], p = 12, qd = (a[4] << 8) | a[5];
        for (int i = 0; i < qd && p < r; i++){ while (p < r && a[p]){ if ((a[p] & 0xC0) == 0xC0){ p++; break; } p += a[p] + 1; } p += 5; }
        for (int i = 0; i < an && p + 10 <= r; i++){
            if ((a[p] & 0xC0) == 0xC0) p += 2; else { while (p < r && a[p]) p += a[p] + 1; p++; }
            int type = (a[p] << 8) | a[p + 1], rdl = (a[p + 8] << 8) | a[p + 9]; p += 10;
            if (type == 1 && rdl == 4 && p + 4 <= r){ memcpy(res, a + p, 4); got = 0; break; }
            p += rdl;
        }
        if (got < 0 && r >= 12) break;
    }
    close(s);
    return got;
}
static int resolve(const char *host, struct in_addr *out){
    if (inet_pton(AF_INET, host, out) == 1) return 0;
    struct in_addr srv;
    for (int i = 0; dns_server(i, &srv); i++) if (dns_query(srv, host, out) == 0) return 0;
    return -1;
}
static int send_all(int s, const unsigned char *b, int n){
    while (n > 0){ int r = send(s, b, n, 0); if (r <= 0){ if (r < 0 && errno == EINTR) continue; return -1; } b += r; n -= r; }
    return 0;
}
static int ws_send(int s, int op, const unsigned char *d, int n){            // klient posila maskovane ramce
    unsigned char h[8 + 4]; int hl = 0;
    h[hl++] = 0x80 | op;
    if (n < 126) h[hl++] = 0x80 | n; else { h[hl++] = 0x80 | 126; h[hl++] = n >> 8; h[hl++] = n; }
    unsigned char m[4]; for (int i = 0; i < 4; i++) m[i] = (unsigned char)(rand() >> 7);
    memcpy(h + hl, m, 4); hl += 4;
    unsigned char *b = malloc(hl + n + 1); if (!b) return -1;
    memcpy(b, h, hl); for (int i = 0; i < n; i++) b[hl + i] = d[i] ^ m[i & 3];
    int r = send_all(s, b, hl + n); free(b); return r;
}
// detsky proces: spojeni s relay, cte radky z 'in' (k odeslani), pise prijate texty jako radky do 'out'
static void net_child(int in, int out, const char *host, int port, const char *path, const char *first){
    signal(SIGPIPE, SIG_IGN);
    srand(getpid() ^ (unsigned)time(NULL));
    struct in_addr ia;
    if (resolve(host, &ia)){ dprintf(out, "!LOST dns\n"); _exit(1); }
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr = ia;
    struct timeval to = { 10, 0 }; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to); setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof to);
    if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof a) < 0){ dprintf(out, "!LOST connect\n"); _exit(1); }
    char req[512];
    int rl = snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                      "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n", path, host);
    if (send_all(s, (unsigned char *)req, rl)){ dprintf(out, "!LOST send\n"); _exit(1); }
    // odpoved HTTP az po prazdny radek (101 Switching Protocols)
    char hb[1024]; int hn = 0;
    while (hn < (int)sizeof hb - 1){
        int r = recv(s, hb + hn, 1, 0); if (r <= 0){ dprintf(out, "!LOST handshake\n"); _exit(1); }
        hn++; hb[hn] = 0;
        if (hn >= 4 && !memcmp(hb + hn - 4, "\r\n\r\n", 4)) break;
    }
    if (!strstr(hb, " 101")){ dprintf(out, "!LOST http\n"); _exit(1); }
    dprintf(out, "!OPEN\n");
    if (first && first[0]) ws_send(s, 1, (const unsigned char *)first, strlen(first));
    to.tv_sec = 0; to.tv_usec = 0; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    unsigned char rb[8192]; int rn = 0;
    char lb[1024]; int ln = 0;
    for (;;){
        struct pollfd pf[2] = { { s, POLLIN, 0 }, { in, POLLIN, 0 } };
        if (poll(pf, 2, 1000) < 0){ if (errno == EINTR) continue; break; }
        if (pf[1].revents & (POLLIN | POLLHUP)){
            char t[512]; int r = read(in, t, sizeof t);
            if (r <= 0) break;                                  // emulator roury zavrel: konec spojeni
            for (int i = 0; i < r; i++){
                if (t[i] == '\n'){ lb[ln] = 0; if (ln) ws_send(s, 1, (unsigned char *)lb, ln); ln = 0; }
                else if (ln < (int)sizeof lb - 1) lb[ln++] = t[i];
            }
        }
        if (pf[0].revents & (POLLIN | POLLHUP | POLLERR)){
            int r = recv(s, rb + rn, sizeof rb - rn, 0);
            if (r <= 0){ dprintf(out, "!LOST closed\n"); break; }
            rn += r;
            for (;;){                                           // cele ramce
                if (rn < 2) break;
                int op = rb[0] & 0x0F, len = rb[1] & 0x7F, hl = 2;
                if (len == 126){ if (rn < 4) break; len = rb[2] << 8 | rb[3]; hl = 4; }
                else if (len == 127){ dprintf(out, "!LOST frame\n"); goto done; }
                int mk = rb[1] & 0x80; if (mk) hl += 4;
                if (rn < hl + len) break;
                unsigned char *d = rb + hl;
                if (mk) for (int i = 0; i < len; i++) d[i] ^= rb[hl - 4 + (i & 3)];
                if (op == 1 || op == 0){                        // text: jeden radek JSON
                    char *z = malloc(len + 2);
                    if (z){ memcpy(z, d, len); for (int i = 0; i < len; i++) if (z[i] == '\n' || z[i] == '\r') z[i] = ' '; z[len] = '\n'; if (write(out, z, len + 1) < 0){} free(z); }
                } else if (op == 9) ws_send(s, 10, d, len);    // ping -> pong se stejnym obsahem
                else if (op == 8){ dprintf(out, "!LOST close\n"); goto done; }
                memmove(rb, rb + hl + len, rn - hl - len); rn -= hl + len;
            }
            if (rn >= (int)sizeof rb){ dprintf(out, "!LOST overflow\n"); break; }
        }
    }
done:
    close(s);
    _exit(0);
}

// ---- rozhrani pro emulator ----
static pid_t nl_pid = -1;
static int nl_to = -1, nl_from = -1;
static char nl_buf[8192]; static int nl_n;
int sapi_link_open;                          // 1 = WebSocket otevreny (prislo !OPEN)
void sapi_link_close(void){
    if (nl_to >= 0) close(nl_to);
    if (nl_from >= 0) close(nl_from);
    nl_to = nl_from = -1;
    if (nl_pid > 0){ kill(nl_pid, SIGTERM); waitpid(nl_pid, NULL, 0); }
    nl_pid = -1; nl_n = 0; sapi_link_open = 0;
}
int sapi_link_start(const char *host, int port, const char *path, const char *first){
    sapi_link_close();
    int a[2], b[2];
    if (pipe(a) || pipe(b)) return -1;
    pid_t p = fork();
    if (p < 0){ close(a[0]); close(a[1]); close(b[0]); close(b[1]); return -1; }
    if (p == 0){ close(a[1]); close(b[0]); net_child(a[0], b[1], host, port, path, first); }
    close(a[0]); close(b[1]);
    nl_pid = p; nl_to = a[1]; nl_from = b[0];
    fcntl(nl_from, F_SETFL, O_NONBLOCK);
    signal(SIGPIPE, SIG_IGN);
    return 0;
}
int sapi_link_active(void){ return nl_pid > 0; }
int sapi_link_send(const char *line){
    if (nl_to < 0) return 0;
    char b[600]; int n = snprintf(b, sizeof b, "%s\n", line);
    return write(nl_to, b, n) == n;
}
// dalsi prijaty radek do 'out' (bez \n): 1 = radek, 0 = nic, -1 = spojeni ztraceno
int sapi_link_take(char *out, int max){
    if (nl_from < 0) return 0;
    for (;;){
        char *nlp = memchr(nl_buf, '\n', nl_n);
        if (nlp){
            int l = nlp - nl_buf; if (l > max - 1) l = max - 1;
            memcpy(out, nl_buf, l); out[l] = 0;
            int used = nlp - nl_buf + 1; memmove(nl_buf, nl_buf + used, nl_n - used); nl_n -= used;
            if (!strncmp(out, "!OPEN", 5)){ sapi_link_open = 1; continue; }
            if (!strncmp(out, "!LOST", 5)){ sapi_link_close(); return -1; }
            return 1;
        }
        if (nl_n >= (int)sizeof nl_buf){ nl_n = 0; }
        int r = read(nl_from, nl_buf + nl_n, sizeof nl_buf - nl_n);
        if (r > 0){ nl_n += r; continue; }
        if (r == 0){ sapi_link_close(); return -1; }            // proces skoncil
        return 0;
    }
}
