// rssViewer.c – RSS přes proxy, český font, 270° rotace, čekání na tlačítko
#define FB_DEV "/dev/fb"
#define PROXY_IP  "90.181.7.141"
#define PROXY_PORT 64080
#define RSS_URL "https://api-web.novinky.cz/v1/timelines/62baab43a1bac57b7436dc07?xml=rss"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>

#include <sys/mman.h>
#include <sys/ioctl.h>
#include <arpa/inet.h>
#include <linux/fb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "fontCZ.h"

// framebuffer
static int fbfd = -1;
static struct fb_var_screeninfo vinfo;
static struct fb_fix_screeninfo finfo;
static unsigned short *fb_ptr = NULL;

// ------------------------------------------------------------
static inline void FL(void){ fflush(stdout); }

// ------------------------------------------------------------
int fb_init(void)
{
    fbfd = open(FB_DEV, O_RDWR);
    if (fbfd < 0) { perror("open fb"); return -1; }

    if (ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) < 0) { perror("FBIOGET_FSCREENINFO"); return -1; }
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) < 0) { perror("FBIOGET_VSCREENINFO"); return -1; }

    size_t fb_size = finfo.line_length * vinfo.yres;
    fb_ptr = mmap(NULL, fb_size, PROT_READ|PROT_WRITE, MAP_SHARED, fbfd, 0);
    if(fb_ptr == MAP_FAILED) { perror("mmap"); return -1; }

    printf("[INFO] FB %ux%u %u bpp\n", vinfo.xres, vinfo.yres, vinfo.bits_per_pixel); FL();
    return 0;
}

// ------------------------------------------------------------
void fb_clear(unsigned short color)
{
    for(int y=0;y<vinfo.yres;y++)
        for(int x=0;x<vinfo.xres;x++)
            fb_ptr[y*(finfo.line_length/2)+x] = color;
}

// ------------------------------------------------------------
int wait_for_any_key()
{
    const char *evs[] = {"/dev/input/event0","/dev/input/event1","/dev/input/event2","/dev/input/event3"};
    int fds[4];
    struct input_event ev;

    for(int i=0;i<4;i++) fds[i]=open(evs[i],O_RDONLY|O_NONBLOCK);

    while(1)
    {
        for(int i=0;i<4;i++)
        {
            if(fds[i]<0) continue;
            int r = read(fds[i], &ev, sizeof(ev));
            if(r==sizeof(ev) && ev.type==1 && ev.value==1)
            {
                for(int k=0;k<4;k++) if(fds[k]>=0) close(fds[k]);
                return 1;
            }
        }
        usleep(10000);
    }
}

// ------------------------------------------------------------
// jednoduchý downloader přes HTTP-proxy
// ------------------------------------------------------------
int download_rss_via_proxy(const char *rss_url, const char *outfile)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if(s<0){perror("socket"); return -1;}

    struct sockaddr_in sa; memset(&sa,0,sizeof(sa));
    sa.sin_family = AF_INET; sa.sin_port = htons(PROXY_PORT);
    if(inet_pton(AF_INET, PROXY_IP, &sa.sin_addr)!=1){perror("inet_pton"); close(s); return -1;}
    if(connect(s,(struct sockaddr*)&sa,sizeof(sa))<0){perror("connect"); close(s); return -1;}

    char req[1024];
    snprintf(req,sizeof(req),
        "GET /?url=%s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n",
        rss_url, PROXY_IP
    );
    send(s, req, strlen(req),0);

    FILE *f=fopen(outfile,"wb"); if(!f){perror("fopen"); close(s); return -1;}

    char buf[4096]; int header=1,hdr_pos=0; const char *delim="\r\n\r\n";
    while(1)
    {
        ssize_t r=recv(s,buf,sizeof(buf),0); if(r<=0) break;
        int start=0;
        if(header)
        {
            for(int i=0;i<r;i++)
            {
                if(buf[i]==delim[hdr_pos]) { hdr_pos++; if(hdr_pos==4){header=0; start=i+1; break; } }
                else hdr_pos=(buf[i]=='\r')?1:0;
            }
            if(header) continue;
        }
        fwrite(buf+start,1,r-start,f);
    }

    fclose(f); close(s); return 0;
}

// ------------------------------------------------------------
// jednoduché parsování <title> z RSS
// ------------------------------------------------------------
void parse_rss_titles(const char *file, char *out, size_t maxlen)
{
    FILE *f=fopen(file,"r"); if(!f){snprintf(out,maxlen,"CHYBA: nelze otevrit soubor!"); return;}
    char line[1024]; out[0]=0;
    while(fgets(line,sizeof(line),f))
    {
        char *t=strstr(line,"<title>");
        char *te=strstr(line,"</title>");
        if(t&&te){t+=7;*te=0; strncat(out,t,maxlen-strlen(out)-3); strncat(out," | ",maxlen-strlen(out)-1);}
    }
    fclose(f);
}

// ------------------------------------------------------------
// Výpis otočený 270° + čekání na tlačítko
// ------------------------------------------------------------
void show_rss_rot270(const char *text)
{
    fb_clear(0x0000);
    int y=SCREEN_WIDTH; // protože rot270
    while(1)
    {
      //  fb_clear(0x0000);
        draw_text_rot270(fb_ptr,text,10,y,COLOR_WHITE);
        y-=1;
        if(y<0) break;
        usleep(40000);
    }

    wait_for_any_key();
}

// ------------------------------------------------------------
void _init(void)
{
    if(fb_init()<0) return;

    fb_clear(0x0000);
    draw_text_rot270(fb_ptr,"Stahuji RSS...",10,10,COLOR_YELLOW);
     usleep(40000);
    if(download_rss_via_proxy(RSS_URL,"/tmp/rss.xml")!=0)
    {
        fb_clear(0x0000);
        draw_text_rot270(fb_ptr,"CHYBA: proxy/stahovani!",10,10,COLOR_WHITE);
        wait_for_any_key();
        return;
    }

    char rss_text[8000];
    parse_rss_titles("/tmp/rss.xml",rss_text,sizeof(rss_text));

    fb_clear(0x0000);
    draw_text_rot270(fb_ptr,"RSS zpravodajstvi:",10,10,COLOR_WHITE);
    draw_text_rot270(fb_ptr,rss_text,10,30,COLOR_YELLOW);
    usleep(40000);
    // scroll
    show_rss_rot270(rss_text);

    printf("[OK] RSS vykresleno\n"); FL();
}

