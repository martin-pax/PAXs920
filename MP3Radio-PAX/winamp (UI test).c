// BMP_RAW_VIEWER.c
// Zobrazení BMP souborů na framebuffer s rotací 270°
// Start: _init()

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <sys/mman.h>
#include <sys/stat.h>

#define FB_DEV "/dev/fb"
#define SKIN_DIR "./skin"
#define DISPLAY_DELAY 1  // sekundy mezi BMP

#pragma pack(push,1)
typedef struct {
    uint16_t bfType;
    uint32_t bfSize;
    uint16_t bfReserved1;
    uint16_t bfReserved2;
    uint32_t bfOffBits;
} BITMAPFILEHEADER;

typedef struct {
    uint32_t biSize;
    int32_t  biWidth;
    int32_t  biHeight;
    uint16_t biPlanes;
    uint16_t biBitCount;
    uint32_t biCompression;
    uint32_t biSizeImage;
    int32_t  biXPelsPerMeter;
    int32_t  biYPelsPerMeter;
    uint32_t biClrUsed;
    uint32_t biClrImportant;
} BITMAPINFOHEADER;
#pragma pack(pop)

// flush helper
static inline void FL(void){ fflush(stdout); }

// převod RGB24 -> RGB565
static inline uint16_t rgb24_to_rgb565(uint8_t r,uint8_t g,uint8_t b){
    return ((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3);
}

// načtení BMP do paměti
uint8_t* loadBMP(const char *filepath, int *w, int *h){
    FILE *f = fopen(filepath,"rb");
    if(!f){ printf("[ERR] fopen(%s) = %d\n", filepath, errno); FL(); return NULL; }

    BITMAPFILEHEADER bfh;
    BITMAPINFOHEADER bih;

    fread(&bfh,sizeof(bfh),1,f);
    fread(&bih,sizeof(bih),1,f);

    if(bfh.bfType != 0x4D42){ printf("[ERR] %s není BMP\n", filepath); FL(); fclose(f); return NULL; }

    *w = bih.biWidth;
    *h = bih.biHeight;
    size_t row_padded = (*w*3 + 3) & ~3;
    size_t buf_size = row_padded * (*h);
    uint8_t *buf = (uint8_t*)malloc(buf_size);
    if(!buf){ printf("[ERR] malloc %lu B\n",(unsigned long)buf_size); FL(); fclose(f); return NULL; }

    fseek(f,bfh.bfOffBits,SEEK_SET);
    fread(buf,1,buf_size,f);
    fclose(f);
    printf("[LOAD] %s w=%d h=%d size=%lu\n", filepath,*w,*h,(unsigned long)buf_size); FL();
    return buf;
}

// framebuffer init
int fb_init(int *fbfd, struct fb_var_screeninfo *vinfo, struct fb_fix_screeninfo *finfo){
    *fbfd = open(FB_DEV,O_RDWR);
    if(*fbfd<0){ perror(FB_DEV); FL(); return -1; }
    if(ioctl(*fbfd, FBIOGET_VSCREENINFO,vinfo)<0){ perror("FBIOGET_VSCREENINFO"); FL(); close(*fbfd); return -1; }
    if(ioctl(*fbfd, FBIOGET_FSCREENINFO,finfo)<0){ perror("FBIOGET_FSCREENINFO"); FL(); close(*fbfd); return -1; }
    printf("[FB] %ux%u %ubpp line=%u\n",vinfo->xres,vinfo->yres,vinfo->bits_per_pixel,finfo->line_length); FL();
    return 0;
}

// vymazání framebufferu
void fb_clear(int fbfd, struct fb_var_screeninfo *vinfo, struct fb_fix_screeninfo *finfo, uint16_t color){
    size_t rowbytes = vinfo->xres * 2;
    uint16_t *row = malloc(rowbytes);
    if(!row) return;
    for(int x=0;x<vinfo->xres;x++) row[x]=color;
    for(int y=0;y<vinfo->yres;y++){
        off_t off = (off_t)y*finfo->line_length;
        pwrite(fbfd,row,rowbytes,off);
    }
    free(row);
}

// vykreslení BMP s rotací 270° do framebufferu
void fb_blit_bmp_270(int fbfd, struct fb_var_screeninfo *vinfo, struct fb_fix_screeninfo *finfo,
                      uint8_t *bmp, int w, int h){
    int fb_w = vinfo->xres;
    int fb_h = vinfo->yres;
    size_t row_padded = (w*3 + 3) & ~3;
    uint16_t *line = malloc(fb_w*2);
    if(!line){ printf("[ERR] malloc line\n"); FL(); return; }

    // rotace 270° s mapováním rohů jak chceš
    for(int y=0;y<h && y<fb_h;y++){
        int syi = y;
        for(int x=0;x<w && x<fb_w;x++){
            int sxi = x;
            size_t bmp_idx = (h-1-syi)*row_padded + sxi*3; // flip Y
            uint8_t b = bmp[bmp_idx];
            uint8_t g = bmp[bmp_idx+1];
            uint8_t r = bmp[bmp_idx+2];
            int dx = fb_w -1 - syi; // pravý horní roh -> pravý dolní
            int dy = sxi;           // levý horní -> pravý horní
            off_t fb_off = (off_t)dy*finfo->line_length + dx*2;
            uint16_t pix = rgb24_to_rgb565(r,g,b);
            pwrite(fbfd,&pix,2,fb_off);
        }
    }
    free(line);
}

// hlavní inicializace
void _init(void){
    printf("[START] RAW/BMP viewer\n"); FL();

    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    int fbfd;
    if(fb_init(&fbfd,&vinfo,&finfo)!=0) return;

    fb_clear(fbfd,&vinfo,&finfo,0x0000);

    DIR *d = opendir(SKIN_DIR);
    if(!d){ perror(SKIN_DIR); FL(); close(fbfd); return; }

    struct dirent *entry;
    while((entry = readdir(d))!=NULL){
        if(entry->d_type != DT_REG) continue;
        size_t len = strlen(entry->d_name);
        if(len<5) continue;
        if(strcmp(entry->d_name+len-4,".bmp")!=0) continue;

        char path[512];
        snprintf(path,sizeof(path),"%s/%s",SKIN_DIR,entry->d_name);
        int w,h;
        uint8_t *bmp = loadBMP(path,&w,&h);
        if(!bmp) continue;

        printf("[BLIT] %s -> framebuffer\n",entry->d_name); FL();
        fb_blit_bmp_270(fbfd,&vinfo,&finfo,bmp,w,h);
        free(bmp);

        sleep(DISPLAY_DELAY);
    }
    closedir(d);

    close(fbfd);
    printf("[DONE] All BMPs displayed.\n"); FL();
}

