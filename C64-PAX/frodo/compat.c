/* compat.c - symboly novejsi nez glibc 2.15 (PAX ma 2.15) dodane vlastni.
   libstdc++ (staticka, kompilovana proti 2.34) je vyzaduje; implementujeme
   pres syscall / trivialne. Zadne vlakno se nespousti (jen this_thread::sleep). */
#define _GNU_SOURCE
#include <sys/syscall.h>
#include <unistd.h>
#include <time.h>
#include <pthread.h>

char __libc_single_threaded = 0;   /* glibc 2.32+; 0 = konzervativni */

int clock_gettime(clockid_t clk, struct timespec *ts){
    return syscall(SYS_clock_gettime, clk, ts);
}
int stat64(const char *p, void *b){ return syscall(SYS_stat64, p, b); }
int lstat64(const char *p, void *b){ return syscall(SYS_lstat64, p, b); }
int fstat64(int fd, void *b){ return syscall(SYS_fstat64, fd, b); }

/* libstdc++ pouziva pro jednorazovou inicializaci; jsme single-threaded */
int pthread_once(pthread_once_t *once, void (*init)(void)){
    volatile int *ctl = (volatile int *)once;
    if (*ctl == 0){ *ctl = 1; if (init) init(); }
    return 0;
}
