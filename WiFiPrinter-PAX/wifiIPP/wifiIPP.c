#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#define PORT 631
#define BUF_SIZE 65536

static void die(const char *msg) {
    perror(msg);
    exit(1);
}

int _init(void) {
    int server_fd, client_fd;
    struct sockaddr_in addr;
    socklen_t addrlen = sizeof(addr);

    printf("[IPP] Startuji IPP emulator na portu %d\n", PORT);
    fflush(stdout);

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) die("socket");

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0)
        die("bind");

    if (listen(server_fd, 5) < 0)
        die("listen");

    printf("[IPP] Cekam na prichozi spojeni...\n");
    fflush(stdout);

    while (1) {
        client_fd = accept(server_fd, (struct sockaddr *)&addr, &addrlen);
        if (client_fd < 0) continue;

        printf("\n[IPP] Klient pripojen\n");
        fflush(stdout);

        uint8_t *buffer = malloc(BUF_SIZE);
        int total = 0;
        int n;

        while ((n = read(client_fd, buffer + total, BUF_SIZE - total)) > 0) {
            total += n;
            if (total >= BUF_SIZE) break;
        }

        printf("[IPP] Prijato %d bajtu\n", total);
        fflush(stdout);

        /* Najdeme konec HTTP hlavicky */
        uint8_t *body = NULL;
        for (int i = 0; i < total - 4; i++) {
            if (memcmp(buffer + i, "\r\n\r\n", 4) == 0) {
                body = buffer + i + 4;
                break;
            }
        }

        if (!body) {
            printf("[IPP] Chyba: nenalezena HTTP hlavicka\n");
            fflush(stdout);
            close(client_fd);
            free(buffer);
            continue;
        }

        int body_len = total - (body - buffer);
        printf("[IPP] Velikost IPP tela: %d bajtu\n", body_len);
        fflush(stdout);

        /* Ulozime raw job */
        FILE *f = fopen("job.bin", "wb");
        if (f) {
            fwrite(body, 1, body_len, f);
            fclose(f);
            printf("[IPP] Job ulozen do job.bin\n");
        } else {
            printf("[IPP] Nelze ulozit job.bin\n");
        }
        fflush(stdout);

        /* Minimalni IPP OK odpoved */
        uint8_t ipp_ok[] = {
            0x01, 0x01,             // IPP 1.1
            0x00, 0x00,             // successful-ok
            0x00, 0x00, 0x00, 0x01, // request-id
            0x03                    // end-of-attributes
        };

        char http_hdr[256];
        int ipp_len = sizeof(ipp_ok);

        int hdr_len = snprintf(http_hdr, sizeof(http_hdr),
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: application/ipp\r\n"
            "Content-Length: %d\r\n"
            "\r\n",
            ipp_len
        );

        write(client_fd, http_hdr, hdr_len);
        write(client_fd, ipp_ok, ipp_len);

        printf("[IPP] Odeslana OK odpoved\n");
        fflush(stdout);

        close(client_fd);
        free(buffer);
    }

    return 0;
}

