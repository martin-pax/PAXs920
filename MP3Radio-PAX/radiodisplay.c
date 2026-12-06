// -----------------------------------------------------------------------------
// PAX S920 – Internetové rádio – STEREO 32000 Hz (stable)
// 48k MP3 -> 32k stereo downsampling (cleanest for PAX audio HAL)
// STOP: '0' nebo '1'
// Hlasitost: '3' = +5 %, '9' = -5 % (0–200 %)
// -----------------------------------------------------------------------------


#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <linux/soundcard.h>
#include <sys/ioctl.h>
#include <sys/mman.h>    // mmap, munmap
#include <termios.h>     // kbd

extern int usleep(unsigned int);

// radio stream
#define HOST "ic2.smcdn.pl"
#define PORT 80
#define PATH "/4070-1.mp3"
#define STATION_NAME "Krakow - RMF"

#define INBUF_SIZE   8192
#define DSP_RATE     32000     // STABILNÍ PRO PAX
#define DSP_CH       2         // stereo
#define AUDIO_USLEEP 1

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

// globální hlasitost (0–200 %)
static int g_volume = 100;

// framebuffer struktura
struct fb_info {
    int fbfd;
    uint16_t *fbp;
    int w,h;
    size_t size;
};

// --- framebuffer 270° ---
static inline uint16_t rgb565(uint8_t r,uint8_t g,uint8_t b){
    return ((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3);
}

void fb_put_pixel_rot270(struct fb_info *fb,int x,int y,uint16_t col){
    if(!fb||!fb->fbp) return;
    int xx = y;
    int yy = fb->h - 1 - x;
    if(xx<0||xx>=fb->w||yy<0||yy>=fb->h) return;
    fb->fbp[yy*fb->w+xx] = col;
}

void fb_rect_rot270(struct fb_info *fb,int x,int y,int w,int h,uint16_t col){
    for(int j=0;j<h;j++)
        for(int i=0;i<w;i++)
            fb_put_pixel_rot270(fb,x+i,y+j,col);
}

#include "font8x8_basic.h"
void fb_char_rot270(struct fb_info *fb,int x,int y,char c,uint16_t col){
    if(c<32||c>127) return;
    const uint8_t *bm = font8x8_basic[c-32];
    for(int j=0;j<8;j++)
        for(int i=0;i<8;i++)
            if(bm[j] & (1<<i))
                fb_put_pixel_rot270(fb,x+i,y+j,col);
}

void fb_text_rot270(struct fb_info *fb,int x,int y,const char *s,uint16_t col){
    while(*s){
        fb_char_rot270(fb,x,y,*s++,col);
        y += 8; // posun podél osy
    }
}

// --- volume aplikace ---
static void apply_volume(short *pcm,int frames,int channels){
    if(g_volume==100) return;
    int total = frames*channels;
    for(int i=0;i<total;i++){
        int v = pcm[i]*g_volume/100;
        if(v>32767) v=32767;
        if(v<-32768) v=-32768;
        pcm[i] = v;
    }
}

// --- otevření DSP ---
static int open_dsp(int rate,int ch){
    int fd = open("/dev/snd/dsp",O_WRONLY);
    if(fd<0) fd=open("/dev/dsp",O_WRONLY);
    if(fd<0){
        printf("[DSP] Nelze otevrit DSP: %s\n", strerror(errno));
        fflush(stdout);
        return -1;
    }
    int fmt=AFMT_S16_LE;
    ioctl(fd,SOUND_PCM_WRITE_BITS,&fmt);
    ioctl(fd,SOUND_PCM_WRITE_CHANNELS,&ch);
    int rr=rate;
    ioctl(fd,SOUND_PCM_WRITE_RATE,&rr);
    printf("[DSP] Pozadovano %d Hz stereo, DSP vraci %d Hz\n", rate, rr);
    fflush(stdout);
    return fd;
}

// --- write all ---
static void write_all(int fd,const void *buf,int len){
    const uint8_t *p=(const uint8_t*)buf;
    int left=len;
    while(left>0){
        int n=write(fd,p,left);
        if(n<0){
            if(errno==EINTR||errno==EAGAIN){ usleep(1000); continue;}
            printf("[DSP] write error: %s\n", strerror(errno)); fflush(stdout);
            return;
        }
        if(n==0){ usleep(1000); continue;}
        left -= n; p += n;
    }
}

// --- otevření klávesnice ---
static int open_kbd(void){
    struct termios t;
    int fd=open("/dev/tty0",O_RDONLY|O_NONBLOCK);
    if(fd>=0){
        tcgetattr(fd,&t);
        t.c_lflag &= ~(ICANON|ECHO);
        tcsetattr(fd,TCSANOW,&t);
        printf("[KBD] '0'/'1' ukonci, '3' +hlas, '9' -hlas\n");
    } else printf("[KBD] /dev/tty0 FAIL\n");
    fflush(stdout);
    return fd;
}

// vrací 1 = stop
static int handle_kbd(int fd){
    if(fd<0) return 0;
    char c;
    int n=read(fd,&c,1);
    if(n>0){
        printf("[KBD] Stisk '%c' (%d)\n", (c>=32&&c<127?c:'.'), (int)c); fflush(stdout);
        if(c=='0'||c=='1') return 1;
        if(c=='3'){ if(g_volume<200) g_volume+=5; printf("[VOL] %d%%\n", g_volume); fflush(stdout);}
        if(c=='9'){ if(g_volume>0) g_volume-=5; printf("[VOL] %d%%\n", g_volume); fflush(stdout);}
    }
    return 0;
}

// --- connect ---
static int connect_stream(void){
    struct hostent *he=gethostbyname(HOST);
    if(!he){ printf("[NET] DNS FAIL\n"); fflush(stdout); return -1;}
    unsigned char *ip=(unsigned char*)he->h_addr_list[0];
    struct in_addr inaddr; memcpy(&inaddr.s_addr,ip,4);
    printf("[NET] %s -> %s\n", HOST, inet_ntoa(inaddr)); fflush(stdout);
    int s=socket(AF_INET,SOCK_STREAM,0);
    struct sockaddr_in addr={0};
    addr.sin_family=AF_INET; addr.sin_port=htons(PORT);
    memcpy(&addr.sin_addr,ip,4);
    if(connect(s,(void*)&addr,sizeof(addr))<0){ printf("[NET] connect FAIL: %s\n", strerror(errno)); fflush(stdout); close(s); return -1;}
    char req[256]; int len=snprintf(req,sizeof(req),
        "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: PAX-RADIO\r\nConnection: close\r\n\r\n",
        PATH, HOST);
    write_all(s,req,len);
    printf("[NET] Pozadavek odeslan.\n"); fflush(stdout);
    return s;
}

// --- skip headers ---
static int skip_headers(int s,uint8_t *buf,int *out_len){
    int len=0; int hdr_end=-1;
    while(1){
        int n=read(s,buf+len,INBUF_SIZE-len);
        if(n<=0) return -1;
        len+=n;
        for(int i=0;i+3<len;i++){
            if(buf[i]=='\r'&&buf[i+1]=='\n'&&buf[i+2]=='\r'&&buf[i+3]=='\n'){ hdr_end=i+4; break;}
        }
        if(hdr_end>=0) break;
    }
    buf[hdr_end]=0;
    printf("----- HEADER BEGIN -----\n%s\n----- HEADER END -----\n", buf); fflush(stdout);
    int remain=len-hdr_end;
    memmove(buf,buf+hdr_end,remain);
    *out_len=remain;
    return 0;
}

// --- 48k stereo -> 32k stereo ---
static int resample_48k_to_32k(const short *in,int samples,short *out){
    double step=48000.0/32000.0;
    double pos=0.0; int out_n=0;
    while((int)pos<samples){
        int i=(int)pos;
        out[out_n*2+0]=in[i*2+0];
        out[out_n*2+1]=in[i*2+1];
        out_n++;
        pos+=step;
    }
    return out_n;
}

// -----------------------------------------------------------------------------
// MAIN – _init()
// -----------------------------------------------------------------------------
void _init(void){
    printf("[RADIO] Start: %s\n", STATION_NAME); fflush(stdout);

    struct fb_info fb={0};
    fb.fbfd=open("/dev/fb",O_RDWR);
    if(fb.fbfd>=0){
        fb.w=320; fb.h=240; fb.size=fb.w*fb.h*2;
        fb.fbp=mmap(NULL,fb.size,PROT_READ|PROT_WRITE,MAP_SHARED,fb.fbfd,0);
        fb_rect_rot270(&fb,0,0,fb.w,fb.h,rgb565(0,0,0));
        fb_text_rot270(&fb,10,10,"Internet Radio",rgb565(255,255,0));
        fb_text_rot270(&fb,10,30,STATION_NAME,rgb565(0,255,0));
    }

    int s=connect_stream();
    if(s<0) return;

    uint8_t buf[INBUF_SIZE]; int buf_len;
    if(skip_headers(s,buf,&buf_len)<0){ printf("[RADIO] Header fail\n"); fflush(stdout); close(s); return;}

    int kbd=open_kbd();

    mp3dec_t dec; mp3dec_init(&dec);
    short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    short outbuf[MINIMP3_MAX_SAMPLES_PER_FRAME];

    int dsp=-1;

    printf("[RADIO] Dekoduji...\n"); fflush(stdout);

    while(1){
        if(handle_kbd(kbd)) break;

        if(buf_len<1024){
            int n=read(s,buf+buf_len,INBUF_SIZE-buf_len);
            if(n<=0) break;
            buf_len+=n;
        }

        mp3dec_frame_info_t fi;
        int samples=mp3dec_decode_frame(&dec,buf,buf_len,pcm,&fi);
        if(fi.frame_bytes==0) continue;

        memmove(buf,buf+fi.frame_bytes,buf_len-fi.frame_bytes);
        buf_len -= fi.frame_bytes;

        if(samples<=0) continue;

        if(dsp<0){ dsp=open_dsp(DSP_RATE,DSP_CH); if(dsp<0) break;}

        int out_samp=resample_48k_to_32k(pcm,samples,outbuf);
        apply_volume(outbuf,out_samp,DSP_CH);
        int bytes=out_samp*2*sizeof(short);
        write_all(dsp,outbuf,bytes);

        usleep(AUDIO_USLEEP);
    }

    printf("[RADIO] STOP.\n"); fflush(stdout);
    if(kbd>=0) close(kbd);
    if(dsp>=0) close(dsp);
    close(s);
    if(fb.fbp) munmap(fb.fbp,fb.size);
    if(fb.fbfd>=0) close(fb.fbfd);
}

