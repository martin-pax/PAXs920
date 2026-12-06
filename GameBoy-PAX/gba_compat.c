// gba_compat.c — stat() bez symbolu GLIBC_2.33 (PAX ma glibc 2.15).
//
// Stara glibc nema exportovane `stat`; stat() byl inline wrapper, ktery volal
// __xstat(_STAT_VER, ...). Napojime se primo na __xstat@GLIBC_2.4.
// Jine jmeno nez nas `stat` -> zadna rekurze (jako u log v AI/glibc_compat.c).

#include <sys/stat.h>

#define STAT_VER_LINUX 3   // _STAT_VER na ARM

extern int __xstat_24(int ver, const char *path, struct stat *buf);
__asm__(".symver __xstat_24, __xstat@GLIBC_2.4");

int stat(const char *path, struct stat *buf){
    return __xstat_24(STAT_VER_LINUX, path, buf);
}

// -nostartfiles vynecha crtbeginS.o, ktery normalne definuje __dso_handle.
// C++ staticke objekty Gambatte ho potrebuji pro registraci destruktoru.
__attribute__((visibility("hidden"))) void *__dso_handle = &__dso_handle;

// Staticky slinkovana libstdc++ (pro Gambatte) chce symboly z novejsi glibc.
// Vsechno je jednovlaknove -> staci jednoduche lokalni (hidden) nahrady.
#include <pthread.h>
extern double pow(double, double);                         // AI/glibc_compat.c
__attribute__((visibility("hidden"))) char __libc_single_threaded = 1;   // GLIBC_2.32
__attribute__((visibility("hidden"))) int pthread_once(pthread_once_t *once, void (*fn)(void)){
    if (*once == PTHREAD_ONCE_INIT){ *once = PTHREAD_ONCE_INIT + 1; fn(); }   // GLIBC_2.34
    return 0;
}
float powf(float b, float e){ return (float)pow(b, e); }   // GLIBC_2.27
