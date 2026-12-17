// ti_compat.c — symboly, ktere na PAXu (glibc 2.15) chybi kvuli staticke libstdc++ (jako AI/zx/zx_compat.c)
#include <pthread.h>
__attribute__((visibility("hidden"))) void *__dso_handle = &__dso_handle;     // -nostartfiles vynecha crtbeginS.o
__attribute__((visibility("hidden"))) char __libc_single_threaded = 1;       // GLIBC_2.32; vse bezi v jednom vlakne
__attribute__((visibility("hidden"))) int pthread_once(pthread_once_t *once, void (*fn)(void)){
    if (*once == PTHREAD_ONCE_INIT){ *once = PTHREAD_ONCE_INIT + 1; fn(); }
    return 0;
}
