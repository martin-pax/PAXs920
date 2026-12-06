/* Most mezi newlib (arm-none-eabi) a kernelem TomTomu (Linux 2.6.13, OABI).
 * newlib vola _open/_read/_sbrk/..., my je prevedeme na swi 0x900000+nr.
 * Pozor: newlib ma jine hodnoty O_* a jinou struct stat nez Linux. */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/times.h>
#include <time.h>

#define NR_exit 1
#define NR_read 3
#define NR_write 4
#define NR_open 5
#define NR_close 6
#define NR_unlink 10
#define NR_lseek 19
#define NR_getpid 20
#define NR_kill 37
#define NR_rename 38
#define NR_mkdir 39
#define NR_brk 45
#define NR_ioctl 54
#define NR_gettimeofday 78
#define NR_munmap 91
#define NR_stat 106
#define NR_fstat 108
#define NR_nanosleep 162
#define NR_mmap2 192

/* obecny syscall: cislo je soucasti instrukce, proto tabulka po jednotlivych cislech */
#define DEF(name, nr)                                                          \
    static long name(long a, long b, long c, long d, long e, long f) {         \
        register long r0 __asm__("r0") = a; register long r1 __asm__("r1") = b; \
        register long r2 __asm__("r2") = c; register long r3 __asm__("r3") = d; \
        register long r4 __asm__("r4") = e; register long r5 __asm__("r5") = f; \
        __asm__ volatile("swi %1" : "+r"(r0) : "i"(0x900000 + (nr)), "r"(r1),   \
                         "r"(r2), "r"(r3), "r"(r4), "r"(r5) : "memory");        \
        return r0;                                                             \
    }
DEF(k_exit, NR_exit)
DEF(k_read, NR_read)
DEF(k_write, NR_write)
DEF(k_open, NR_open)
DEF(k_close, NR_close)
DEF(k_unlink, NR_unlink)
DEF(k_lseek, NR_lseek)
DEF(k_getpid, NR_getpid)
DEF(k_kill, NR_kill)
DEF(k_rename, NR_rename)
DEF(k_mkdir, NR_mkdir)
DEF(k_brk, NR_brk)
DEF(k_ioctl, NR_ioctl)
DEF(k_gettimeofday, NR_gettimeofday)
DEF(k_munmap, NR_munmap)
DEF(k_stat, NR_stat)
DEF(k_fstat, NR_fstat)
DEF(k_nanosleep, NR_nanosleep)
DEF(k_mmap2, NR_mmap2)

static long ret(long r) {
    if ((unsigned long)r > 0xfffff000UL) { errno = -r; return -1; }
    return r;
}

/* --- verejne pomocne funkce pro frontend (bez newlib wrapperu) --- */
long tt_ioctl(int fd, unsigned long req, void *arg) { return ret(k_ioctl(fd, req, (long)arg, 0, 0, 0)); }
void *tt_mmap(void *addr, unsigned long len, int prot, int flags, int fd, long off) {
    long r = k_mmap2((long)addr, len, prot, flags, fd, off >> 12);
    if ((unsigned long)r > 0xfffff000UL) { errno = -r; return (void *)-1; }
    return (void *)r;
}
int tt_munmap(void *a, unsigned long len) { return ret(k_munmap((long)a, len, 0, 0, 0, 0)); }
int tt_nanosleep(long sec, long nsec) { long ts[2] = {sec, nsec}; return ret(k_nanosleep((long)ts, 0, 0, 0, 0, 0)); }

/* --- newlib syscall backend --- */
static int conv_flags(int f) {
    int l = f & 3;                       /* O_RDONLY/O_WRONLY/O_RDWR shodne */
    if (f & O_CREAT) l |= 0100;
    if (f & O_EXCL) l |= 0200;
    if (f & O_TRUNC) l |= 01000;
    if (f & O_APPEND) l |= 02000;
    if (f & O_NONBLOCK) l |= 04000;
    return l;
}
int tt_open(const char *p, int linux_flags) { return ret(k_open((long)p, linux_flags, 0644, 0, 0, 0)); }

int _open(const char *path, int flags, int mode) { return ret(k_open((long)path, conv_flags(flags), mode, 0, 0, 0)); }
int _close(int fd) { return ret(k_close(fd, 0, 0, 0, 0, 0)); }
int _read(int fd, void *b, size_t n) { return ret(k_read(fd, (long)b, n, 0, 0, 0)); }
int _write(int fd, const void *b, size_t n) { return ret(k_write(fd, (long)b, n, 0, 0, 0)); }
off_t _lseek(int fd, off_t o, int w) { return ret(k_lseek(fd, o, w, 0, 0, 0)); }
int _unlink(const char *p) { return ret(k_unlink((long)p, 0, 0, 0, 0, 0)); }
int _rename(const char *a, const char *b) { return ret(k_rename((long)a, (long)b, 0, 0, 0, 0)); }
int rename(const char *a, const char *b) { return _rename(a, b); }
int mkdir(const char *p, mode_t m) { return ret(k_mkdir((long)p, m, 0, 0, 0, 0)); }
int _getpid(void) { return k_getpid(0, 0, 0, 0, 0, 0); }
int _kill(int pid, int sig) { return ret(k_kill(pid, sig, 0, 0, 0, 0)); }
void _exit(int code) { for (;;) k_exit(code, 0, 0, 0, 0, 0); }
int _isatty(int fd) { return fd <= 2; }
int _link(const char *a, const char *b) { errno = EMLINK; return -1; }
int _fork(void) { errno = EAGAIN; return -1; }
int _wait(int *s) { errno = ECHILD; return -1; }
int _execve(const char *n, char *const a[], char *const e[]) { errno = ENOMEM; return -1; }
clock_t _times(struct tms *t) { return -1; }

/* Linux ARM struct stat: mode je u16 na offsetu 8, size u32 na offsetu 20, mtime na 40 */
static void conv_stat(const unsigned char *k, struct stat *st) {
    memset(st, 0, sizeof *st);
    st->st_mode = *(const unsigned short *)(k + 8);
    st->st_size = *(const unsigned long *)(k + 20);
    st->st_mtime = *(const unsigned long *)(k + 40);
}
int _fstat(int fd, struct stat *st) {
    unsigned long k[16];
    long r = ret(k_fstat(fd, (long)k, 0, 0, 0, 0));
    if (r == 0) conv_stat((unsigned char *)k, st);
    return r;
}
int _stat(const char *p, struct stat *st) {
    unsigned long k[16];
    long r = ret(k_stat((long)p, (long)k, 0, 0, 0, 0));
    if (r == 0) conv_stat((unsigned char *)k, st);
    return r;
}

int _gettimeofday(struct timeval *tv, void *tz) {
    long k[2];
    long r = ret(k_gettimeofday((long)k, 0, 0, 0, 0, 0));
    if (tv) { tv->tv_sec = k[0]; tv->tv_usec = k[1]; }
    return r;
}

void *_sbrk(ptrdiff_t inc) {
    static unsigned long cur;
    if (!cur) cur = k_brk(0, 0, 0, 0, 0, 0);
    unsigned long old = cur, want = cur + inc;
    if (inc && (unsigned long)k_brk(want, 0, 0, 0, 0, 0) != want) { errno = ENOMEM; return (void *)-1; }
    cur = want;
    return (void *)old;
}

/* --- vstupni bod: [sp] = argc, argv[], NULL, envp[] --- */
extern int main(int, char **);
extern void __libc_init_array(void);
char **environ;
void c_start(long *sp) {
    int argc = sp[0];
    char **argv = (char **)(sp + 1);
    environ = argv + argc + 1;
    __libc_init_array();
    exit(main(argc, argv));
}
__asm__(".global _start\n_start:\n  mov r0, sp\n  bl c_start\n");
/* newlib __libc_init_array/__libc_fini_array je volaji; crti/crtn nelinkujeme */
void _init(void) {}
void _fini(void) {}
