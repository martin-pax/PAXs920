// cr_zlib.c - rozbaleni zabudovanych disket TNS (zlib z ../unrealspeccy/3rdparty/zlib)
#include "zlib.h"
int cr_inflate(const unsigned char *src, unsigned srclen, unsigned char *dst, unsigned dstlen){
    uLongf n = dstlen;
    return uncompress(dst, &n, src, srclen) == Z_OK ? (int)n : -1;
}
