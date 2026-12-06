// -----------------------------------------------------------------------------
// PAX S920 – Internetové rádio – STEREO 32000 Hz (stable)
// STOP: '0' nebo '1'
// Hlasitost: '3' = +5 %, '9' = -5 % (0–200 %)
// Prepinani stanic: '4' = predchozi, '5' = dalsi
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

extern int usleep(unsigned int);

#define INBUF_SIZE   16384
#define DSP_RATE     32000
#define DSP_CH       2
#define AUDIO_USLEEP 800
#define MAX_REDIRECTS 3

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

// -----------------------------------------------------------------------------
// Definice stanic
// -----------------------------------------------------------------------------
typedef struct {
    const char *host;
    int port;
    const char *path;
    const char *name;
} station_t;

station_t stations[] = {
    {"mdr-284280-0.cast.mdr.de", 80, "/mdr/284280/0/mp3/high/stream.mp3", "MDR High"},
    {"ic2.smcdn.pl", 80, "/4070-1.mp3", "Krakow"},
    {"icecast1.play.cz", 80, "/signal128.mp3", "SIGNAL.cz"},
    {"retroserver.streamr.ru", 8043, "/retro128", "Retro64"}
};
#define NUM_STATIONS (sizeof(stations)/sizeof(stations[0]))

static int current_station = 0;

// -----------------------------------------------------------------------------
// Globální hlasitost
// -----------------------------------------------------------------------------
static int g_volume = 50;

// -----------------------------------------------------------------------------
// Funkce pro hlasitost
// -----------------------------------------------------------------------------
static void apply_volume(short *pcm, int frames, int channels) {
    if (g_volume==100) return;
    int total = frames*channels;
    for(int i=0;i<total;i++){
        int v=pcm[i];
        v=(v*g_volume)/100;
        if(v>32767) v=32767;
        if(v<-32768) v=-32768;
        pcm[i]=(short)v;
    }
}

// ---------- DSP ----------
static int open_dsp(int rate,int ch){
    int fd=open("/dev/snd/dsp",O_WRONLY);
    if(fd<0) fd=open("/dev/dsp",O_WRONLY);
    if(fd<0){ printf("[DSP] Nelze otevrit DSP: %s\n", strerror(errno)); fflush(stdout); return -1; }
    int fmt=AFMT_S16_LE;
    ioctl(fd,SOUND_PCM_WRITE_BITS,&fmt);
    ioctl(fd,SOUND_PCM_WRITE_CHANNELS,&ch);
    int rr=rate;
    ioctl(fd,SOUND_PCM_WRITE_RATE,&rr);
    printf("[DSP] Pozadovano %d Hz stereo, DSP vraci %d Hz\n",rate,rr);
    fflush(stdout);
    return fd;
}

// ---------- write_all ----------
static void write_all(int fd,const void *buf,int len){
    const uint8_t *p=buf; int left=len;
    while(left>0){
        int n=write(fd,p,left);
        if(n<0){ usleep(1000); continue; }
        left-=n; p+=n;
    }
}

// ---------- klavesnice ----------
static int open_kbd(void){
    int fd=open("/dev/tty0",O_RDONLY|O_NONBLOCK);
    if(fd>=0) printf("[KBD] 0/1=STOP 3/+hlas 9/-hlas 4=predchozi 5=dalsi\n");
    else printf("[KBD] /dev/tty0 FAIL\n");
    fflush(stdout);
    return fd;
}

// vraci 1=stop, 2=prev station, 3=next station, 0=pokracovat, -1=nic
static int handle_kbd(int fd){
    if(fd<0) return 0;
    char c; int n=read(fd,&c,1);
    if(n>0){
        printf("[KBD] Stisk '%c'\n",(c>=32&&c<127?c:'.')); fflush(stdout);
        if(c=='0'||c=='1') return 1;
        if(c=='3'){ if(g_volume<200) g_volume+=5; printf("[VOL] %d%%\n",g_volume); fflush(stdout); }
        if(c=='9'){ if(g_volume>0) g_volume-=5; printf("[VOL] %d%%\n",g_volume); fflush(stdout); }
        if(c=='4') return 2; // predchozi stanice
        if(c=='5') return 3; // dalsi stanice
    }
    return 0;
}

// ---------- connect TCP ----------
static int connect_tcp(const char *host,int port){
    struct hostent *he=gethostbyname(host);
    if(!he){ printf("[NET] DNS FAIL (%s)\n",host); fflush(stdout); return -1; }
    unsigned char *ip=(unsigned char*)he->h_addr_list[0];
    struct in_addr inaddr; memcpy(&inaddr.s_addr,ip,4);
    printf("[NET] %s -> %s\n",host,inet_ntoa(inaddr));
    int s=socket(AF_INET,SOCK_STREAM,0);
    if(s<0){ printf("[NET] socket FAIL: %s\n",strerror(errno)); fflush(stdout); return -1; }
    struct sockaddr_in addr;
    addr.sin_family=AF_INET; addr.sin_port=htons(port); memcpy(&addr.sin_addr,ip,4);
    if(connect(s,(void*)&addr,sizeof(addr))<0){ printf("[NET] connect FAIL: %s\n",strerror(errno)); fflush(stdout); close(s); return -1; }
    return s;
}

// ---------- send GET ----------
static int send_get(int s,const char *host,const char *path){
    char req[1024];
    int len=snprintf(req,sizeof(req),
        "GET %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "User-Agent: PAX-RADIO\r\n"
        "Icy-MetaData: 1\r\n"
        "Connection: close\r\n\r\n",path,host);
    write_all(s,req,len);
    printf("[NET] Pozadavek odeslan.\n"); fflush(stdout);
    return 0;
}

// ---------- skip headers ----------
static int skip_headers(int s,uint8_t *buf,int *out_len,char *location,size_t loclen){
    int len=0,hdr_end=-1;
    while(1){
        int n=read(s,buf+len,INBUF_SIZE-len);
        if(n<=0) return -1;
        len+=n;
        for(int i=0;i+3<len;i++){ if(buf[i]=='\r'&&buf[i+1]=='\n'&&buf[i+2]=='\r'&&buf[i+3]=='\n'){ hdr_end=i+4; break; } }
        if(hdr_end>=0) break;
    }
    int slen=0;
    for(int i=0;i<hdr_end;i++){ if(buf[i]=='\r'&&buf[i+1]=='\n'){ slen=i; break; } }
    char status_line[128]; memcpy(status_line,buf,slen); status_line[slen]=0;
    printf("----- STATUS LINE -----\n%s\n",status_line);
    printf("----- HEADER BEGIN -----\n%.*s\n----- HEADER END -----\n",hdr_end,(char*)buf); fflush(stdout);

    location[0]=0;
    if(strncmp(status_line,"HTTP/1.1 3",10)==0){
        char *p=strstr((char*)buf,"Location:");
        if(p){ p+=9; while(*p==' ') p++; char *q=strchr(p,'\r'); if(!q) q=strchr(p,'\n'); if(q){ size_t n=q-p; if(n>=loclen)n=loclen-1; memcpy(location,p,n); location[n]=0; } }
    }
    int remain=len-hdr_end;
    memmove(buf,buf+hdr_end,remain);
    *out_len=remain;
    return 0;
}

// ---------- parse URL ----------
static int parse_url(const char *url,char *host,int *port,char *path){
    if(!url||!host||!port||!path) return -1;
    if(strncmp(url,"http://",7)!=0) return -1;
    url+=7;
    const char *slash=strchr(url,'/');
    if(!slash) return -1;
    size_t hlen=slash-url; if(hlen>=256) hlen=255; memcpy(host,url,hlen); host[hlen]=0;
    *port=80; strncpy(path,slash,1024-1); path[1023]=0;
    return 0;
}

// ---------- resample 48k->32k ----------
static int resample_48k_to_32k(const short *in,int samples,short *out){
    double step=48000.0/32000.0; double pos=0.0; int out_n=0;
    while((int)pos<samples){ int i=(int)pos; out[out_n*2+0]=in[i*2+0]; out[out_n*2+1]=in[i*2+1]; out_n++; pos+=step; }
    return out_n;
}

// -----------------------------------------------------------------------------
// MAIN – _init()
// -----------------------------------------------------------------------------
void _init(void){
    printf("[RADIO] Start: STEREO 32000 Hz (0/1=STOP,3/+hlas,9/-hlas,4/5=prepinani)\n"); fflush(stdout);
    int kbd=open_kbd();
    mp3dec_t dec; mp3dec_init(&dec);
    short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME]; short outbuf[MINIMP3_MAX_SAMPLES_PER_FRAME];
    mp3dec_frame_info_t fi;
    int dsp=-1; long long played=0;

    char host[256],path[1024],location[1024]; int port=80;
    uint8_t buf[INBUF_SIZE]; int buf_len=0;

    while(1){
        station_t st=stations[current_station];
        strcpy(host,st.host); strcpy(path,st.path); port=st.port;
        int attempt=0;
        while(attempt<MAX_REDIRECTS){
            int s=connect_tcp(host,port);
            if(s<0){ printf("[RADIO] Chyba otevreni streamu, cekam 2s\n"); sleep(2); attempt++; continue; }
            send_get(s,host,path);
            if(skip_headers(s,buf,&buf_len,location,sizeof(location))<0){ close(s); attempt++; continue; }
            if(location[0]){ parse_url(location,host,&port,path); close(s); attempt++; sleep(1); continue; }
            printf("[RADIO] Dekoduji: %s\n",st.name); fflush(stdout);
            
            
            printf("[RADIO] FB: STEREO 32000 Hz (Optimalizovano pro PAX)\n");
    
    // --- FRAMEBUFFER INIT ---
    srand(time(NULL)); 
    fbfd = open("/dev/fb", O_RDWR);
    if (fbfd >= 0) {
        size_t fb_size = (size_t)fb_width * fb_height * 2;
        fbp = (uint16_t*)mmap(0, fb_size, PROT_READ|PROT_WRITE, MAP_SHARED, fbfd, 0);
        if (fbp != MAP_FAILED) {
            // *** KLÍČOVÝ KROK 1: Smazání /dev/fb (vymazání bufferu černou barvou) ***
            memset(fbp, 0, fb_size);
            printf("[FB] Framebuffer inicializovan a vymazan.\n");
            
            // *** KLÍČOVÝ KROK 2: Vykreslení textu "RADIO KRAKOW" NA VÝŠKU (ASCII) ***
            // Bezpečné ASCII pro maximální kompatibilitu s jednoduchými fonty.
            const char *title_ascii = "Krakow"; 
            
            int scale = 4; 
            // X-pozice je X-osa pro VŠECHNY znaky. Nastavíme blízko levého okraje.
            int x_pos = 20; 
            // Y-pozice je počátek svislého textu.
            int y_pos = 10; 

            // Barva: Jasně žlutá (0xFFE0 v RGB565)
            draw_text_vertical(fbp, x_pos, y_pos, title_ascii, 0xFFE0, scale); 

        } else {
            printf("[FB] mmap FAIL.\n"); close(fbfd); fbfd = -1;
        }
    } else {
        printf("[FB] Nelze otevrit /dev/fb. Pokracuji bez grafiky.\n");
    }
    fflush(stdout);
        printf("[FB] STOP.\n"); fflush(stdout);

    // --- Cleanup ---
    if (fbp != MAP_FAILED) munmap(fbp, (size_t)fb_width * fb_height * 2);
    if (fbfd >= 0) close(fbfd);
    // -------------------------

            // hlavni smycka
            while(1){
                int k = handle_kbd(kbd);
                if(k==1){ close(s); goto finish; }
                if(k==2){ current_station--; if(current_station<0) current_station=NUM_STATIONS-1; close(s); goto next_station; }
                if(k==3){ current_station=(current_station+1)%NUM_STATIONS; close(s); goto next_station; }

                if(buf_len<2048){ int n=read(s,buf+buf_len,INBUF_SIZE-buf_len); if(n<=0){ printf("[NET] server zavrel spojeni\n"); fflush(stdout); break; } buf_len+=n; }

                int samples=mp3dec_decode_frame(&dec,buf,buf_len,pcm,&fi);
                if(fi.frame_bytes==0) {
               // VHB  if(buf_len>INBUF_SIZE/2){ memmove(buf,buf+buf_len/2,buf_len-buf_len/2); buf_len-=buf_len/2; } 
                 continue; }
                memmove(buf,buf+fi.frame_bytes,buf_len-fi.frame_bytes); buf_len-=fi.frame_bytes;
                if(samples<=0) continue;
                if(dsp<0){ dsp=open_dsp(DSP_RATE,DSP_CH); if(dsp<0){ close(s); goto finish; } }
                int out_samp=resample_48k_to_32k(pcm,samples,outbuf);
                apply_volume(outbuf,out_samp,DSP_CH);
                write_all(dsp,outbuf,out_samp*2*sizeof(short));
                usleep(AUDIO_USLEEP);
            }
            close(s);
        }
    next_station:
        ;
    }

finish:
    printf("[RADIO] STOP.\n"); fflush(stdout);
    if(kbd>=0) close(kbd);
    if(dsp>=0) close(dsp);
}

