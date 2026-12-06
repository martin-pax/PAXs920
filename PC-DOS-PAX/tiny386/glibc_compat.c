// glibc_compat.c — nahrada za pow/log/fcntl bez symbolu GLIBC_2.29/2.28.
//
// PAX ma glibc 2.15. Nas toolchain (glibc 2.35) linkuje pow/log/exp/exp2/log2
// jako @GLIBC_2.29 a fcntl jako @GLIBC_2.28 - na zarizeni chybi.
//
// Driv zkousene `.symver log,log@GLIBC_2.4` zpusobilo NEKONECNOU REKURZI:
// odkaz log@GLIBC_2.4 se za behu navazal zpet na nas vlastni exportovany log.
//
// Reseni: log/pow implementujeme sami a pouzivame JEN stare libm funkce
// (frexp/ldexp/floor = GLIBC_2.4). Nas log/pov prebije libm (interpozice),
// ale vola jen tyhle stare funkce - zadna rekurze, zadna 2.29 zavislost.
// fcntl smerujeme primo na syscall.

#include <stdarg.h>
#include <sys/syscall.h>

extern double frexp(double x, int *e);   // GLIBC_2.4
extern double ldexp(double x, int e);    // GLIBC_2.4
extern double floor(double x);           // GLIBC_2.4
extern long   syscall(long n, ...);      // GLIBC_2.4

#define LN2 0.69314718055994530942

// prirozeny logaritmus pres frexp + atanh radu
double log(double x){
    if (x <= 0.0) return -708.0;            // vyhneme se NaN/inf smyckam
    int e;
    double m = frexp(x, &e);                // x = m * 2^e, m v [0.5,1)
    if (m < 0.70710678118654752440){ m *= 2.0; e -= 1; } // m do [~0.707,~1.414)
    double z = (m - 1.0) / (m + 1.0);
    double z2 = z * z, term = z, sum = z;
    for (int i = 3; i < 25; i += 2){ term *= z2; sum += term / i; }
    return 2.0 * sum + (double)e * LN2;     // log(m) + e*ln2
}

// e^x pres rozklad na 2^k * e^r (r male), e^r Taylorem; ldexp dela *2^k
static double cmpt_exp(double x){
    if (x >  709.0) return 1e308;
    if (x < -709.0) return 0.0;
    double k = floor(x / LN2 + 0.5);
    double r = x - k * LN2;                  // |r| <= ln2/2 ~ 0.3466
    double term = 1.0, sum = 1.0;
    for (int i = 1; i < 16; i++){ term *= r / i; sum += term; }
    return ldexp(sum, (int)k);
}

double pow(double b, double e){
    if (b == 0.0) return (e == 0.0) ? 1.0 : 0.0;
    if (b > 0.0)  return cmpt_exp(e * log(b));
    // b < 0: jen pro celociselne exponenty (v PicoDrive se nepouziva)
    double r = cmpt_exp(e * log(-b));
    long ei = (long)e;
    return (ei & 1) ? -r : r;
}

int fcntl(int fd, int cmd, ...){
    va_list ap; va_start(ap, cmd);
    long arg = va_arg(ap, long);
    va_end(ap);
#ifdef __NR_fcntl64
    return (int)syscall(__NR_fcntl64, fd, cmd, arg);
#else
    return (int)syscall(__NR_fcntl, fd, cmd, arg);
#endif
}

// --- pc386 (tiny386): clock_gettime je v nove glibc @GLIBC_2.17 (stara ho ma v librt) ---
struct timespec;
int clock_gettime(int clk, struct timespec *ts){
#ifdef __NR_clock_gettime
    return (int)syscall(__NR_clock_gettime, clk, ts);
#else
    return -1;
#endif
}

// log2 je @GLIBC_2.29 (pouziva jen x87 emulace fpu.c)
double log2(double x){ return log(x) / LN2; }
