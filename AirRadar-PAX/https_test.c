// -----------------------------------------------------------------------------
// https_test.c – krátký test: umí náš https.c navázat TLS a stáhnout pár bajtů?
//
// Build (stejný vzor jako `make` pro wifi.so, spusť z wifiupdate/):
//
//   arm-none-eabi-gcc -shared -fPIC \
//     -I /usr/arm-linux-gnueabi/include/ \
//     -I ../external/mbedtls/include/ \
//     -I ../external/mbedtls/tf-psa-crypto/include/ \
//     -I ../external/mbedtls/tf-psa-crypto/drivers/builtin/include/ \
//     -o https_test.so https_test.c https.c mbedtls_entropy.c \
//     ../external/mbedtls/build/library/libmbedtls.a \
//     ../external/mbedtls/build/library/libmbedx509.a \
//     ../external/mbedtls/build/library/libmbedcrypto.a \
//     -nostartfiles -static
//
// Spuštění na zařízení (stejný trik jako copy_module_to_libosal +
// run_L_and_Loader v hodiny.c, jen ručně přes shell, který už na zařízení máš):
//
//   cp https_test.so /data/app/MAINAPP/lib/libosal.so
//   /data/app/MAINAPP/L ""
//   /data/app/MAINAPP/Loader ""
//
// (cesty LIB_OSAL_PATH / L_PATH / LOADER_PATH over podle hodiny.c - pokud se
// liší, uprav.)
//
// Vypisuje každý krok na stdout a hned dělá fflush, ať to vidíš i když program
// spadne nebo zamrzne v handshaku - sleduj to přes ten samý shell/log, kde
// vidíš i ostatní printf hlášky z hodiny.c.
// -----------------------------------------------------------------------------

#include "wifi_config.h"

#if !USE_HTTPS
#include <stdio.h>
int main(void) {
    printf("USE_HTTPS je 0 - v wifi_config.h nejni HTTPS zapnuty.\n");
    fflush(stdout);
    return 1;
}
#else

#include "https.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <mbedtls/error.h>

static const char *kHost = "opendata.adsb.fi";
static const char *kPath = "/api/v3/lat/50.0755/lon/14.4378/dist/50";

// https.c očekává my_log() dodaný z wifi.c - dáváme si vlastní minimální verzi,
// ať nemusíme linkovat celé wifi.c s jeho závislostmi.
void my_log(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    fflush(stdout);
}

// Entry point stejný jako u ostatních modulů (viz hodiny.c) - Loader volá _init(),
// ne standardní main().
int _init(void) {
    printf("[1] start https_test\n");
    fflush(stdout);

    https_session_t s;

    printf("[2] volam https_connect(host=%s)\n", kHost);
    fflush(stdout);

    if (https_connect(&s, kHost) != 0) {
        printf("[FAIL] https_connect selhal, viz [ERR] hlaska vyse\n");
        fflush(stdout);
        return 1;
    }
    printf("[3] TLS handshake OK\n");
    fflush(stdout);

    char req[512];
    int req_len = snprintf(req, sizeof(req),
        "GET %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "User-Agent: pax-s920-radar-test\r\n"
        "Connection: close\r\n"
        "\r\n",
        kPath, kHost);

    printf("[4] posilam GET request (%d bajtu):\n%s\n", req_len, req);
    fflush(stdout);

    int written = 0;
    while (written < req_len) {
        int ret = mbedtls_ssl_write(&s.ssl, (const unsigned char *)req + written,
                                     req_len - written);
        if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
            continue;
        }
        if (ret < 0) {
            char errbuf[128];
            mbedtls_strerror(ret, errbuf, sizeof(errbuf));
            printf("[FAIL] mbedtls_ssl_write: -0x%04x (%s)\n", -ret, errbuf);
            fflush(stdout);
            https_session_free(&s);
            return 1;
        }
        written += ret;
        printf("[5] odeslano %d/%d bajtu\n", written, req_len);
        fflush(stdout);
    }

    printf("[6] cekam na odpoved...\n");
    fflush(stdout);

    unsigned char buf[1024];
    int total = 0;
    int chunks = 0;

    for (;;) {
        int ret = mbedtls_ssl_read(&s.ssl, buf, sizeof(buf) - 1);

        if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
            continue;
        }
        if (ret == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
            printf("[7] server zavrel spojeni (peer close notify)\n");
            fflush(stdout);
            break;
        }
        if (ret == 0) {
            printf("[7] EOF, spojeni ukonceno\n");
            fflush(stdout);
            break;
        }
        if (ret < 0) {
            char errbuf[128];
            mbedtls_strerror(ret, errbuf, sizeof(errbuf));
            printf("[FAIL] mbedtls_ssl_read: -0x%04x (%s)\n", -ret, errbuf);
            fflush(stdout);
            break;
        }

        buf[ret] = '\0';
        chunks++;
        total += ret;
        printf("[8] chunk #%d, %d bajtu (celkem %d):\n%s\n", chunks, ret, total, buf);
        fflush(stdout);

        // Vytáhni si aspoň status řádek při prvním chunku, ať víš hned, jestli je 200.
        if (chunks == 1) {
            char status_line[64] = {0};
            const char *nl = strstr((char *)buf, "\r\n");
            if (nl) {
                size_t len = (size_t)(nl - (char *)buf);
                if (len >= sizeof(status_line)) len = sizeof(status_line) - 1;
                memcpy(status_line, buf, len);
                status_line[len] = '\0';
                printf("[9] HTTP status radek: %s\n", status_line);
                fflush(stdout);
            }
        }
    }

    printf("[10] hotovo, celkem prijato %d bajtu v %d chuncich\n", total, chunks);
    fflush(stdout);

    https_session_free(&s);
    printf("[11] session uzavrena, konec\n");
    fflush(stdout);
    return 0;
}

#endif  // USE_HTTPS
