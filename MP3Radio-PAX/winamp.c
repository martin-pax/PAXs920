// pax_mp3_player_fb.c
// Rychlý MP3 přehrávač pro PAX S920
// Výpis názvu skladby na framebuffer + exit tlačítko

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <linux/soundcard.h>
#include <linux/fb.h>
#include <sys/mman.h>
#include <ctype.h>

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

#define DSP_RATE 32000
#define DSP_CH   2
#define INBUF_SIZE 32768
#define PCM_BUF_SIZE (MINIMP3_MAX_SAMPLES_PER_FRAME*2)
#define FB_DEV "/dev/fb"

// ---------------- PAX klávesnice ----------------
static inline char pax_getkey(void) {
    static int fd = -1;
    if(fd < 0){
        fd = open("/dev/tty0", O_RDONLY | O_NONBLOCK);
        if(fd < 0){ perror("open /dev/tty0"); return 0; }
    }
    char ch = 0;
    ssize_t r = read(fd, &ch, 1);
    if(r <= 0) return 0;
    return ch;
}

// ---------------- framebuffer ----------------
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static int fbfd=-1;
static uint16_t *fbmem=NULL;
static size_t fbsize=0;

static int fb_init(void){
    fbfd = open(FB_DEV, O_RDWR);
    if(fbfd < 0){ perror("fb open"); return -1; }
    if(ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo)<0){ perror("FBIOGET_FSCREENINFO"); return -1; }
    if(ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo)<0){ perror("FBIOGET_VSCREENINFO"); return -1; }
    fbsize = finfo.smem_len;
    fbmem = mmap(0, fbsize, PROT_READ|PROT_WRITE, MAP_SHARED, fbfd, 0);
    if(fbmem == MAP_FAILED){ perror("mmap"); return -1; }
    return 0;
}

static void fb_clear(uint16_t color){
    for(size_t i=0;i<fbsize/2;i++) fbmem[i]=color;
}

// jednoduchý font 8x8
#include "font8x8_basic.h"

static void fb_draw_char(int x, int y, char c, uint16_t color){
    if(c<32 || c>127) return;
    for(int i=0;i<8;i++){
        uint8_t line = font8x8_basic[(uint8_t)c-32][i];
        for(int j=0;j<8;j++){
            if(line & (1<<j)){
                int px = x+j;
                int py = y+i;
                if(px<vinfo.xres && py<vinfo.yres) fbmem[py*vinfo.xres+px] = color;
            }
        }
    }
}

static void fb_draw_text(int x,int y,const char *s,uint16_t color){
    while(*s){
        fb_draw_char(x,y,*s,color);
        x+=8;
        s++;
    }
}

// ---------------- DSP ----------------
static int open_dsp(int rate,int ch){
    int fd = open("/dev/snd/dsp",O_WRONLY);
    if(fd<0) fd=open("/dev/dsp",O_WRONLY);
    if(fd<0){ return -1; }
    int fmt = AFMT_S16_LE;
    ioctl(fd,SOUND_PCM_WRITE_BITS,&fmt);
    ioctl(fd,SOUND_PCM_WRITE_CHANNELS,&ch);
    int rr=rate;
    ioctl(fd,SOUND_PCM_WRITE_RATE,&rr);
    return fd;
}

static void write_all(int fd,const short *buf,int frames){
    write(fd,buf,frames*DSP_CH*sizeof(short));
}

static int resample_48k_to_32k(const short *in,int frames,short *out){
    double step=48000.0/32000.0;
    double pos=0.0; int out_frames=0;
    while((int)pos<frames){
        int i=(int)pos;
        out[out_frames*2+0]=in[i*2+0];
        out[out_frames*2+1]=in[i*2+1];
        out_frames++;
        pos+=step;
    }
    return out_frames;
}

// ---------------- play MP3 ----------------
static int play_mp3(const char *filename){
    FILE *f=fopen(filename,"rb");
    if(!f) return -1;

    uint8_t inbuf[INBUF_SIZE];
    size_t buf_len = fread(inbuf,1,INBUF_SIZE,f);

    mp3dec_t dec; mp3dec_init(&dec);
    short pcm[PCM_BUF_SIZE];
    short outbuf[PCM_BUF_SIZE];

    int dsp=-1;
    int exit_flag=0;

    fb_clear(0x0000);
    fb_draw_text(10,10,filename,0xFFFF);

    while(buf_len>0){
        mp3dec_frame_info_t fi;
        int samples=mp3dec_decode_frame(&dec,inbuf,buf_len,pcm,&fi);
        if(fi.frame_bytes==0){ buf_len=0; break; }
        memmove(inbuf,inbuf+fi.frame_bytes,buf_len-fi.frame_bytes);
        buf_len-=fi.frame_bytes;
        if(samples<=0) continue;
        if(dsp<0){ dsp=open_dsp(DSP_RATE,DSP_CH); if(dsp<0) break; }

        int out_frames = (fi.hz==48000) ? resample_48k_to_32k(pcm,samples,outbuf) : samples;
        if(fi.hz!=48000) memcpy(outbuf,pcm,samples*DSP_CH*sizeof(short));

        write_all(dsp,outbuf,out_frames);

        // doplnění bufferu
        if(buf_len<1024){
            size_t n=fread(inbuf+buf_len,1,INBUF_SIZE-buf_len,f);
            if(n==0) break;
            buf_len+=n;
        }

        // kontrola tlačítka pro exit
        char ch = pax_getkey();
        if(ch=='.') { exit_flag=1; break; }
    }

    if(dsp>=0) close(dsp);
    fclose(f);
    return exit_flag;
}

// ---------------- _init ----------------
void _init(void){
    if(fb_init()!=0) return;

    DIR *d = opendir("rockbox");
    if(!d) return;

    struct dirent *entry;
    char files[256][256];
    int file_count=0;

    while((entry=readdir(d))!=NULL){
        if(strstr(entry->d_name,".mp3")){
            snprintf(files[file_count],256,"rockbox/%s",entry->d_name);
            file_count++;
        }
    }
    closedir(d);

    // seznam skladeb
    fb_clear(0x0000);
    fb_draw_text(10,10,"Seznam skladeb:",0xFFFF);
    for(int i=0;i<file_count;i++){
        char line[128];
        snprintf(line,sizeof(line),"%2d: %s",i+1,files[i]);
        fb_draw_text(10,30+i*10,line,0xFFFF);
    }

    sleep(2); // chvíli ukázat seznam

    // přehrávání
    for(int i=0;i<file_count;i++){
        int exit_now = play_mp3(files[i]);
        if(exit_now) break;
    }

    fb_clear(0x0000);
    fb_draw_text(10,10,"Konec prehravani",0xFFFF);
    sleep(1);
    munmap(fbmem,fbsize);
    close(fbfd);
}

