/* Minimalni OABI syscally pro TomTom (kernel 2.6, ARM920T, stare ABI).
 * OABI: cislo syscallu je v instrukci swi (0x900000 + nr), argumenty r0-r5. */
#ifndef OABI_H
#define OABI_H
typedef unsigned long ulong;

#define SYS(nr) (0x900000 + (nr))
#define __NR_exit 1
#define __NR_read 3
#define __NR_write 4
#define __NR_open 5
#define __NR_close 6
#define __NR_ioctl 54
#define __NR_nanosleep 162
#define __NR_mmap2 192

#define DEF_SYSCALL(name, nr)                                                  \
static inline long name(long a, long b, long c, long d, long e, long f) {     \
    register long r0 __asm__("r0") = a; register long r1 __asm__("r1") = b;    \
    register long r2 __asm__("r2") = c; register long r3 __asm__("r3") = d;    \
    register long r4 __asm__("r4") = e; register long r5 __asm__("r5") = f;    \
    __asm__ volatile("swi %1" : "+r"(r0) : "i"(SYS(nr)), "r"(r1), "r"(r2),     \
                     "r"(r3), "r"(r4), "r"(r5) : "memory");                    \
    return r0;                                                                 \
}
DEF_SYSCALL(sc_exit, __NR_exit)
DEF_SYSCALL(sc_read, __NR_read)
DEF_SYSCALL(sc_write, __NR_write)
DEF_SYSCALL(sc_open, __NR_open)
DEF_SYSCALL(sc_close, __NR_close)
DEF_SYSCALL(sc_ioctl, __NR_ioctl)
DEF_SYSCALL(sc_nanosleep, __NR_nanosleep)
DEF_SYSCALL(sc_mmap2, __NR_mmap2)
#endif
