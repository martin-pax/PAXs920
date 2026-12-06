// TELETEXT.c
// Teletext: PAX input -> proxy PNG -> RGB565 -> /dev/fb
// Start: _init(); hodně diagnostiky + fflush

#define TT_KEY TT_KEY_PAX  // pro PAX terminál
#define PROXY_IP  "90.181.7.141"
#define PROXY_PORT 64080
#define TT_CHANNEL "CT2"
#define FB_DEV     "/dev/fb"
// Stara picture.php je mrtva; teletext.ceskatelevize.cz je JS SPA (vraci HTML).
// Nove CT API vraci obrazek stranky jako webp (OVERENO, 200 image/webp):
//   https://api-teletext.ceskatelevize.cz/pages/<CODE>/image.webp?t=<ts>
// <CODE> = cislo stranky (3 cislice), volitelne + subpage pismeno (napr. 148, 764A).
// ?t= je cache-buster (meni se kazdy dotaz). Proxy prevadi webp -> RGB565.
#define API_HOST    "api-teletext.ceskatelevize.cz"
//#define PATH_FMT   "/services-old/teletext/picture.php?channel=%s&page=%03d"
#define PATH_FMT    "/pages/%03d/image.webp?t=%lu"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <ctype.h>

static inline void FL(void){ fflush(stdout); }

// ---------- URL encode ----------
static void url_encode(char *dst, const char *src, size_t size){
    const char *hex="0123456789ABCDEF";
    size_t i=0;
    for(; *src && i+3<size; src++){
        if( ('a'<=*src && *src<='z') || ('A'<=*src && *src<='Z') || ('0'<=*src && *src<='9')
            || *src=='-' || *src=='_' || *src=='.' || *src=='~' ){
            dst[i++]=*src;
        } else {
            dst[i++]='%';
            dst[i++]=hex[(*src>>4)&0xF];
            dst[i++]=hex[*src&0xF];
        }
    }
    dst[i]=0;
}

// ---------- PAX klávesnice ----------
#if TT_KEY==TT_KEY_PAX
static inline char pax_getkey(void){
    static int fd=-1;
    if(fd<0){
        fd=open("/dev/tty0", O_RDONLY | O_NONBLOCK);
        if(fd<0){ perror("open /dev/tty0"); return 0; }
    }
    char ch=0;
    ssize_t r=read(fd,&ch,1);
    if(r<=0) return 0;
    return ch;
}
#endif

static char GET_KEY(void){
#if TT_KEY==TT_KEY_PAX
    return pax_getkey();
#else
    char ch=0;
    read(STDIN_FILENO,&ch,1);
    return ch;
#endif
}

// ---------- TCP/HTTP ----------
static int tcp_connect(const char *ip,int port){
    int s=socket(AF_INET,SOCK_STREAM,0);
    if(s<0){ printf("[ERR] socket(): %d\n", errno); FL(); return -1; }
    struct sockaddr_in sa; memset(&sa,0,sizeof(sa));
    sa.sin_family=AF_INET; sa.sin_port=htons((uint16_t)port);
    if(inet_pton(AF_INET,ip,&sa.sin_addr)!=1){ printf("[ERR] inet_pton(%s)\n",ip); FL(); close(s); return -1; }
    if(connect(s,(struct sockaddr*)&sa,sizeof(sa))<0){ printf("[ERR] connect(): %d\n",errno); FL(); close(s); return -1; }
    return s;
}

static uint8_t* http_get_to_mem(const char *ip,int port,const char *path,size_t *out_len){
    int s=tcp_connect(ip,port);
    if(s<0) return NULL;

    char req[512];
    int n=snprintf(req,sizeof(req),
        "GET %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "Connection: close\r\n\r\n", path, ip);
    if(n<=0 || n>=(int)sizeof(req)){ printf("[ERR] snprintf req\n"); FL(); close(s); return NULL; }
    if(send(s,req,(size_t)n,0)!=n){ printf("[ERR] send errno=%d\n",errno); FL(); close(s); return NULL; }

    const char *delim="\r\n\r\n";
    size_t hdr=0; int body=0;
    size_t cap=65536,len=0;
    uint8_t *buf=(uint8_t*)malloc(cap);
    if(!buf){ printf("[ERR] malloc\n"); FL(); close(s); return NULL; }

    char chunk[4096];
    for(;;){
        ssize_t r=recv(s,chunk,sizeof(chunk),0);
        if(r==0) break;
        if(r<0){ printf("[ERR] recv %d\n",errno); FL(); free(buf); close(s); return NULL; }
        size_t off=0;
        if(!body){
            for(ssize_t i=0;i<r;i++){
                if(chunk[i]==delim[hdr]){ hdr++; if(hdr==4){ body=1; off=i+1; break; } }
                else hdr=(chunk[i]=='\r')?1:0;
            }
            if(!body) continue;
        }
        size_t avail=(size_t)r-off;
        if(len+avail>cap){
            size_t ncap=(len+avail)*2;
            uint8_t *nb=(uint8_t*)realloc(buf,ncap);
            if(!nb){ printf("[ERR] realloc\n"); FL(); free(buf); close(s); return NULL; }
            buf=nb; cap=ncap;
        }
        memcpy(buf+len,chunk+off,avail); len+=avail;
    }
    close(s);
    *out_len=len;
    return buf;
}

// ---------- Framebuffer ----------
static int fb_init(int *fbfd, struct fb_var_screeninfo *vinfo, struct fb_fix_screeninfo *finfo){
    *fbfd=open(FB_DEV,O_RDWR);
    if(*fbfd<0){ printf("[ERR] open(%s): %d\n",FB_DEV,errno); FL(); return -1; }
    if(ioctl(*fbfd, FBIOGET_FSCREENINFO,finfo)<0){ printf("[ERR] FBIOGET_FSCREENINFO\n"); FL(); close(*fbfd); return -1; }
    if(ioctl(*fbfd, FBIOGET_VSCREENINFO,vinfo)<0){ printf("[ERR] FBIOGET_VSCREENINFO\n"); FL(); close(*fbfd); return -1; }
    printf("[INFO] FB: %ux%u %ubpp line=%u\n",vinfo->xres,vinfo->yres,vinfo->bits_per_pixel,finfo->line_length); FL();
    if(vinfo->bits_per_pixel!=16){ printf("[WARN] FB neni 16bpp, budu psat RGB565\n"); FL(); }
    return 0;
}

static void fb_clear(int fbfd,const struct fb_var_screeninfo *vinfo,const struct fb_fix_screeninfo *finfo,uint16_t color){
    int W=vinfo->xres,H=vinfo->yres;
    size_t rowbytes=(size_t)W*2;
    uint16_t *row=(uint16_t*)malloc(rowbytes);
    if(!row) return;
    for(int x=0;x<W;x++) row[x]=color;
    for(int y=0;y<H;y++){
        off_t off=(off_t)y*finfo->line_length;
        pwrite(fbfd,row,rowbytes,off);
    }
    free(row);
}

static inline uint16_t rgb565_from_be(const uint8_t *p){ return (uint16_t)p[0]<<8 | p[1]; }

static void fb_blit_scaled_rgb565(int fbfd,const struct fb_var_screeninfo *vinfo,const struct fb_fix_screeninfo *finfo,const uint8_t *dataBE,int srcW,int srcH){
    int FBW=vinfo->xres,FBH=vinfo->yres;
    float sx=(float)FBW/(float)srcW,sy=(float)FBH/(float)srcH,s=(sx<sy)?sx:sy;
    int DW=(int)(srcW*s); if(DW<1) DW=1;
    int DH=(int)(srcH*s); if(DH<1) DH=1;
    int offX=(FBW-DW)/2, offY=(FBH-DH)/2;

    printf("[INFO] Blit %dx%d -> %dx%d @(%d,%d)\n", srcW, srcH, DW, DH, offX, offY); FL();

    uint16_t *line=(uint16_t*)malloc((size_t)DW*2);
    if(!line){ printf("[ERR] malloc line\n"); FL(); return; }

    for(int y=0;y<DH;y++){
        int syi=(int)((float)y*(float)srcH/(float)DH);
        size_t base_row=(size_t)syi*(size_t)srcW*2;
        for(int x=0;x<DW;x++){
            int sxi=(int)((float)x*(float)srcW/(float)DW);
            size_t idx=base_row+(size_t)sxi*2;
            line[x]=rgb565_from_be(dataBE+idx);
        }
        off_t fb_off=(off_t)(offY+y)*finfo->line_length+(off_t)offX*2;
        pwrite(fbfd,line,(size_t)DW*2,fb_off);
    }
    free(line);
}

// ---------- Stažení a diagnostika stránky ----------
static int fetch_and_show_page(int page){
    char url[256];
    char encoded[512];
    char proxy_path[512];
    static unsigned long tt_ts = 0;   // cache-buster, meni se kazdy dotaz
    snprintf(url,sizeof(url),"https://" API_HOST PATH_FMT, page, tt_ts++);
    url_encode(encoded,url,sizeof(encoded));
    snprintf(proxy_path,sizeof(proxy_path),"/?url=%s",encoded);

    printf("[GET] http://%s:%d -> %s\n",PROXY_IP,PROXY_PORT,url); FL();

    size_t blen=0;
    uint8_t *buf=http_get_to_mem(PROXY_IP,PROXY_PORT,proxy_path,&blen);
    if(!buf){ printf("[FAIL] download\n"); FL(); return -1; }

    printf("[INFO] Staženo: %lu B\n",(unsigned long)blen); FL();

    if(blen<12 || !(buf[0]=='R' && buf[1]=='G' && buf[2]=='B' && buf[3]=='5' && buf[4]=='6' && buf[5]=='5')){
        printf("[FAIL] Neocekavana hlavička\n"); FL();
        if(blen>0){
            printf("[DBG] Prvni 16B: "); for(size_t i=0;i<16 && i<blen;i++) printf("%02X ",buf[i]); printf("\n");
        }
        free(buf);
        return -1;
    }

    int W=(int)(buf[8]|(buf[9]<<8));
    int H=(int)(buf[10]|(buf[11]<<8));
    printf("[INFO] Rozměry: W=%d H=%d\n", W,H); FL();

    const uint8_t *pix=buf+12;
    size_t need=(size_t)W*(size_t)H*2;
    if(blen<12+need){ printf("[FAIL] Nedostatek dat W=%d H=%d\n",W,H); FL(); free(buf); return -1; }

    int fbfd=-1; struct fb_var_screeninfo vinfo; struct fb_fix_screeninfo finfo;
    if(fb_init(&fbfd,&vinfo,&finfo)!=0){ free(buf); return -1; }
    fb_clear(fbfd,&vinfo,&finfo,0x0000);
    fb_blit_scaled_rgb565(fbfd,&vinfo,&finfo,pix,W,H);
    close(fbfd);

    printf("[INFO] prvni 8 pixelu RGB565 BE: ");
    for(int i=0;i<16;i+=2){
        uint16_t px=rgb565_from_be(pix+i);
        printf("%04X ",px);
    }
    printf("\n");

    free(buf);
    printf("[DONE] Stránka %03d zobrazena.\n",page); FL();
    return 0;
}

// ---------- Čtení čísla stránky ----------
static int read_page_from_input(void){
    char buf[8]; int len=0;
    memset(buf,0,sizeof(buf));

    printf("\nTeletext page (3 digits, Enter, q/ESC=exit): "); FL();

    for(;;){
        char ch=GET_KEY();
        if(ch==0) continue;

        if(ch=='\r'||ch=='\n'){
            if(len==0){ printf("\n"); FL(); return -1; }
            buf[len]=0;
            int page=atoi(buf);
            printf("\n[INPUT] page=%d\n",page); FL();
            return page;
        }
        if(ch==27||ch=='q'||ch=='Q') return -2;
        if(ch==0x7F||ch==0x08){ if(len>0){ len--; printf("\b \b"); FL(); } continue; }
        if(isdigit((unsigned char)ch)){ if(len<3){ buf[len++]=ch; write(STDOUT_FILENO,&ch,1); FL(); } continue; }
    }
}

// ---------- MAIN ----------
void _init(void){
    printf("[START] Teletext input -> proxy -> framebuffer\n"); FL();

    int current=101;
    fetch_and_show_page(current);

    for(;;){
        int p=read_page_from_input();
        if(p==-2){ printf("[EXIT]\n"); FL(); break; }
        if(p>=0){ if(p>999)p%=1000; fetch_and_show_page(p); }
    }

    printf("[BYE]\n"); FL();
}

int main(){ _init(); return 0; }

