// sord_compat.c — stat() pro PAX: stara glibc ma jen __xstat@GLIBC_2.4 (stejne jako AI/zx/zx_compat.c)
#include <sys/stat.h>
#define STAT_VER_LINUX 3   // _STAT_VER na ARM
extern int __xstat_24(int ver, const char *path, struct stat *buf);
__asm__(".symver __xstat_24, __xstat@GLIBC_2.4");
int stat(const char *path, struct stat *buf){ return __xstat_24(STAT_VER_LINUX, path, buf); }
