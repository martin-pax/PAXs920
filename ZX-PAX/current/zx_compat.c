// zx_compat.c — symboly, ktere na PAXu (glibc 2.15) chybi nebo je -nostartfiles vynechal.
// Stejny princip jako GBAdev/gba_compat.c; pow/log/fcntl resi ../glibc_compat.c.

#include <sys/stat.h>
#include <pthread.h>

#define STAT_VER_LINUX 3   // _STAT_VER na ARM

// stat/fstat/lstat: stara glibc je ma jen jako __xstat/__fxstat/__lxstat (GLIBC_2.4)
extern int __xstat_24(int ver, const char *path, struct stat *buf);
extern int __fxstat_24(int ver, int fd, struct stat *buf);
extern int __lxstat_24(int ver, const char *path, struct stat *buf);
__asm__(".symver __xstat_24, __xstat@GLIBC_2.4");
__asm__(".symver __fxstat_24, __fxstat@GLIBC_2.4");
__asm__(".symver __lxstat_24, __lxstat@GLIBC_2.4");
int stat(const char *path, struct stat *buf){ return __xstat_24(STAT_VER_LINUX, path, buf); }
int fstat(int fd, struct stat *buf){ return __fxstat_24(STAT_VER_LINUX, fd, buf); }
int lstat(const char *path, struct stat *buf){ return __lxstat_24(STAT_VER_LINUX, path, buf); }

// -nostartfiles vynecha crtbeginS.o s __dso_handle (registrace C++ destruktoru)
__attribute__((visibility("hidden"))) void *__dso_handle = &__dso_handle;

// staticka libstdc++ chce symboly novejsi glibc; vse bezi v jednom vlakne
__attribute__((visibility("hidden"))) char __libc_single_threaded = 1;   // GLIBC_2.32
__attribute__((visibility("hidden"))) int pthread_once(pthread_once_t *once, void (*fn)(void)){
    if (*once == PTHREAD_ONCE_INIT){ *once = PTHREAD_ONCE_INIT + 1; fn(); }   // GLIBC_2.34
    return 0;
}
