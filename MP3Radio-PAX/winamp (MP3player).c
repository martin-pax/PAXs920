// pax_mp3_player_dsp_fast.c
// Rychlý MP3 přehrávač pro PAX S920, OSS /dev/dsp, 32kHz stereo
// Bufferování + resampling 48kHz -> 32kHz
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

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

#define DSP_RATE 32000
#define DSP_CH   2
#define INBUF_SIZE 32768        // 32kB buffer pro vstup
#define PCM_BUF_SIZE (MINIMP3_MAX_SAMPLES_PER_FRAME*2)  // stereo

// --- DSP ---
static int open_dsp(int rate,int ch){
    int fd = open("/dev/snd/dsp",O_WRONLY);
    if(fd<0) fd=open("/dev/dsp",O_WRONLY);
    if(fd<0){ printf("[DSP] Chyba: %s\n", strerror(errno)); return -1; }
    int fmt=AFMT_S16_LE;
    ioctl(fd,SOUND_PCM_WRITE_BITS,&fmt);
    ioctl(fd,SOUND_PCM_WRITE_CHANNELS,&ch);
    int rr=rate;
    ioctl(fd,SOUND_PCM_WRITE_RATE,&rr);
    return fd;
}

// --- write all ---
static void write_all(int fd,const short *buf,int frames){
    write(fd,buf,frames*DSP_CH*sizeof(short));
}

// --- resample 48kHz -> 32kHz ---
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

// --- play MP3 soubor ---
static void play_mp3(const char *filename){
    printf("[MP3] Prehravam: %s\n",filename); fflush(stdout);
    FILE *f=fopen(filename,"rb");
    if(!f){ printf("[MP3] Chyba: nelze otevrit %s\n",filename); return; }

    uint8_t inbuf[INBUF_SIZE];
    size_t buf_len = fread(inbuf,1,INBUF_SIZE,f);

    mp3dec_t dec; mp3dec_init(&dec);
    short pcm[PCM_BUF_SIZE];
    short outbuf[PCM_BUF_SIZE];

    int dsp=-1;

    while(buf_len>0){
        mp3dec_frame_info_t fi;
        int samples=mp3dec_decode_frame(&dec,inbuf,buf_len,pcm,&fi);
        if(fi.frame_bytes==0){ buf_len=0; break; }

        memmove(inbuf,inbuf+fi.frame_bytes,buf_len-fi.frame_bytes);
        buf_len -= fi.frame_bytes;

        if(samples<=0) continue;

        if(dsp<0){ dsp=open_dsp(DSP_RATE,DSP_CH); if(dsp<0) break; }

        int out_frames = samples;
        if(fi.hz==48000) out_frames = resample_48k_to_32k(pcm,samples,outbuf);
        else memcpy(outbuf,pcm,samples*DSP_CH*sizeof(short));

        write_all(dsp,outbuf,out_frames);

        // doplnění bufferu
        if(buf_len<1024){
            size_t n=fread(inbuf+buf_len,1,INBUF_SIZE-buf_len,f);
            if(n==0) break;
            buf_len+=n;
        }
    }

    if(dsp>=0) close(dsp);
    fclose(f);
    printf("[MP3] Soubor %s prehran\n",filename); fflush(stdout);
}

// --- _init ---
void _init(void){
    printf("[INIT] Spoustim MP3 prehravac rockbox\n"); fflush(stdout);
    DIR *d=opendir("rockbox");
    if(!d){ perror("[INIT] Nelze otevrit rockbox"); return; }
    struct dirent *entry;
    int file_count=0;
    while((entry=readdir(d))!=NULL){
        if(strstr(entry->d_name,".mp3")){
            file_count++;
            char path[512];
            snprintf(path,sizeof(path),"rockbox/%s",entry->d_name);
            play_mp3(path);
        }
    }
    closedir(d);
    printf("[INIT] Hotovo, celkem prehrano %d souboru\n",file_count); fflush(stdout);
}

