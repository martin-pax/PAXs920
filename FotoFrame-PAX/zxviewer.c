#include <stdio.h>
#include <dirent.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <sys/mman.h>
#include <termios.h>
#include <sys/select.h>

#define SCR_DIR "lib"
#define MAX_FILES 10000
#define SCR_SIZE 6912

#define TT_KEY_PAX 1
#define TT_KEY TT_KEY_PAX  // PAX klávesnice

char files[MAX_FILES][256];
int file_count=0;

uint8_t zx[SCR_SIZE];

// ---------- PAX klávesnice ----------
static char GET_KEY(void){
#if TT_KEY==TT_KEY_PAX
    static int fd=-1;
    if(fd<0){
        fd=open("/dev/tty0", O_RDONLY | O_NONBLOCK);
        if(fd<0){ perror("open /dev/tty0"); return 0; }
    }

    fd_set rfds;
    struct timeval tv;
    FD_ZERO(&rfds);
    FD_SET(fd, &rfds);
    tv.tv_sec = 0;
    tv.tv_usec = 0; // non-blocking

    int ret = select(fd+1, &rfds, NULL, NULL, &tv);
    if(ret>0 && FD_ISSET(fd,&rfds))
    {
        char ch=0;
        ssize_t r=read(fd,&ch,1);
        if(r>0) return ch;
    }
    return 0;

#else
    char ch=0;
    struct timeval tv={0,0};
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(0,&rfds);
    if(select(1,&rfds,NULL,NULL,&tv)>0 && FD_ISSET(0,&rfds))
        read(0,&ch,1);
    return ch;
#endif
}

// --------------------------

int has_scr(char *n)
{
    int l=strlen(n);
    if(l<4) return 0;
    return !strcasecmp(n+l-4,".scr");
}

void scan_dir()
{
    DIR *d;
    struct dirent *de;

    printf("[DEBUG] scan scr directory\n");
    fflush(stdout);

    d=opendir(SCR_DIR);
    if(!d) return;

    while((de=readdir(d)))
    {
        if(has_scr(de->d_name))
        {
            snprintf(files[file_count],256,"%s/%s",SCR_DIR,de->d_name);
            file_count++;
            if(file_count>=MAX_FILES) break;
        }
    }
    closedir(d);
    printf("[DEBUG] found %d files\n",file_count);
    fflush(stdout);
}

int load_scr(char *name)
{
    FILE *f=fopen(name,"rb");
    if(!f) return 0;
    fread(zx,1,SCR_SIZE,f);
    fclose(f);
    return 1;
}

uint16_t zxcolor(int c)
{
    uint16_t v=0;
    if(c&1) v|=0xF800;
    if(c&2) v|=0x07E0;
    if(c&4) v|=0x001F;
    return v;
}

void clear_fb(uint8_t *fb,long size)
{
    memset(fb,0,size);
}

void draw_scr(uint8_t *fb,
              struct fb_var_screeninfo vinfo,
              struct fb_fix_screeninfo finfo)
{
    int offx=(vinfo.xres-256)/2;
    int offy=(vinfo.yres-192)/2;
    int stride=finfo.line_length;

    for(int y=0;y<192;y++)
    {
        int row =
            ((y & 0x07) << 8) |
            ((y & 0x38) << 2) |
            ((y & 0xC0) << 5);

        uint16_t *dst=(uint16_t*)(fb+(y+offy)*stride)+offx;

        for(int xb=0;xb<32;xb++)
        {
            uint8_t pix=zx[row+xb];
            uint8_t attr=zx[6144+(y>>3)*32+xb];

            int ink=attr&7;
            int paper=(attr>>3)&7;

            for(int b=0;b<8;b++)
            {
                int col=(pix&(0x80>>b))?ink:paper;
                dst[xb*8+b]=zxcolor(col);
            }
        }
    }
}

void _init()
{
    printf("[DEBUG] ZX SCR viewer start\n");
    fflush(stdout);

    scan_dir();
    if(file_count==0) return;

    int fb=open("/dev/fb",O_RDWR);
    if(fb<0)
    {
        printf("[ERROR] fb open\n");
        fflush(stdout);
        return;
    }

    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;

    ioctl(fb,FBIOGET_VSCREENINFO,&vinfo);
    ioctl(fb,FBIOGET_FSCREENINFO,&finfo);

    printf("[DEBUG] FB %dx%d stride=%d bpp=%d\n",
           vinfo.xres,vinfo.yres,finfo.line_length,vinfo.bits_per_pixel);
    fflush(stdout);

    long screensize=finfo.smem_len;
    uint8_t *fbp=mmap(0,screensize,PROT_READ|PROT_WRITE,MAP_SHARED,fb,0);
    if(fbp==MAP_FAILED)
    {
        printf("[ERROR] mmap\n");
        fflush(stdout);
        close(fb);
        return;
    }

    int index=0;

    while(1)
    {
        if(index>=file_count) index=0;

        printf("[DEBUG] show %s\n",files[index]);
        fflush(stdout);

        if(load_scr(files[index]))
        {
            clear_fb(fbp,screensize);   // černé okraje
            draw_scr(fbp,vinfo,finfo);
        }

        // 30 s ale přerušitelné klávesou
        for(int t=0;t<30000;t++)
        {
//            usleep(10000); // 10 ms
            if(GET_KEY())
            {
                printf("[DEBUG] key pressed -> exit\n");
                fflush(stdout);
                munmap(fbp,screensize);
                close(fb);
                return;
            }
        }

        index++;
    }
}
