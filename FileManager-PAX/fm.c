// fm.c - dvoupanelovy spravce souboru pro PAX S920 (HODINy strana 1, klavesa 7 -> fm.so)
// v0.2: 4 orientace (lezato 2 panely / na stojato 1 panel), sipky premapovane dle natoceni,
//   prohlizec obrazku (stb_image), F-klavesy = FUNC + cislice.
//   ALPHA = otocit o 90 st. (lezato<->na stojato).  F1 levy, F2 pravy, F3 View, F5 Copy, F8 Delete.
//   sipky 2/8 nahoru/dolu, 4/6 o stranku, zelena = vstup/otevrit, zluta = o uroven vys (..), X = konec.
// Build: arm-linux-gnueabi-gcc -O2 -fPIC -fsigned-char -std=gnu99 -w -shared -nostartfiles -o fm.so fm.c ../glibc_compat.c -lm
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <linux/input.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#include "stb_image.h"
#include "font8x8_basic.h"

typedef uint16_t color_t;
#define SW 320
#define SH 240
#define FB_PATH "/dev/fb"
#define CFG "/data/app/MAINAPP/fm.cfg"
#define START_DIR "/data/app/MAINAPP"

static int g_rot = 2;                 // 0/2 = lezato (sirka 320, 2 panely), 1/3 = na stojato (sirka 240, 1 panel)
#define PORTRAIT (g_rot & 1)
#define VW (PORTRAIT ? SH : SW)       // logicka sirka
#define VH (PORTRAIT ? SW : SH)       // logicka vyska

#define RGB(r,g,b) ((color_t)((((r)&0xF8)<<8)|(((g)&0xFC)<<3)|((b)>>3)))
#define C_BG     RGB(0,0,80)
#define C_PANEL  RGB(10,10,40)
#define C_TXT    RGB(220,220,220)
#define C_DIR    RGB(120,200,255)
#define C_SEL    RGB(0,0,160)
#define C_SELTX  RGB(255,255,0)
#define C_HDR    RGB(40,60,130)
#define C_FKEY   RGB(0,120,120)
#define C_FKTX   RGB(230,255,255)
#define C_ACT    RGB(0,200,0)

#define SC_1 2
#define SC_2 3
#define SC_3 4
#define SC_4 5
#define SC_5 6
#define SC_6 7
#define SC_7 8
#define SC_8 9
#define SC_9 10
#define SC_0 11
#define SC_YEL 14
#define SC_ENTER 28
#define SC_ALPHA 69
#define SC_FUNC 102
#define SC_ESC 223

static color_t *g_fb;
static color_t g_cv[SW*SH];           // logicke platno (indexovano [vy*VW + vx])
static int g_kfd = -1;

// ---------- kresleni ----------
static void cv_clear(color_t c){ int vw=VW,vh=VH; for (int i=0;i<vw*vh;i++) g_cv[i]=c; }
static void cv_fill(int x,int y,int w,int h,color_t c){
    int vw=VW,vh=VH;
    for (int yy=y; yy<y+h; yy++) for (int xx=x; xx<x+w; xx++)
        if ((unsigned)xx<(unsigned)vw && (unsigned)yy<(unsigned)vh) g_cv[yy*vw+xx]=c;
}
static void cv_char(int x,int y,char ch,color_t col){
    int vw=VW,vh=VH;
    if (ch<32||ch>127) ch='?';
    const uint8_t *g=font8x8_basic[(int)ch-32];
    for (int ry=0;ry<8;ry++) for (int rx=0;rx<8;rx++)
        if (g[ry]&(1<<rx)){ int px=x+rx,py=y+ry; if ((unsigned)px<(unsigned)vw&&(unsigned)py<(unsigned)vh) g_cv[py*vw+px]=col; }
}
static void cv_text(int x,int y,const char *s,color_t col,int maxch){
    for (int n=0; *s && n<maxch; s++,n++,x+=8) cv_char(x,y,*s,col);
}
// logicke platno (VW x VH) -> fb (320x240) otocene o g_rot*90
static void present(void){
    if (!g_fb) return;
    const int W=SW,H=SH,vw=VW;
    for (int vy=0; vy<VH; vy++){
        const color_t *s=g_cv+vy*vw;
        color_t *d; int dx;
        switch (g_rot){
            case 0:  d=g_fb+vy*W;                     dx=1;  break;
            case 1:  d=g_fb+(W-1-vy);                 dx=W;  break;
            case 2:  d=g_fb+(H-1-vy)*W+(W-1);         dx=-1; break;
            default: d=g_fb+(H-1)*W+vy;               dx=-W; break;
        }
        for (int x=0;x<vw;x++,d+=dx) *d=s[x];
    }
}

// ---------- vstup ----------
static int key_get(void){
    if (g_kfd<0) return 0;
    struct input_event ev; int r=0;
    while (read(g_kfd,&ev,sizeof ev)==(int)sizeof ev)
        if (ev.type==EV_KEY && ev.value==1) r=ev.code;
    return r;
}
static int key_wait(void){ int k; while(!(k=key_get())) usleep(20000); return k; }
// premapovani sipek dle natoceni: vraci logicky smer 'U'/'D'/'L'/'R' nebo 0
enum { A_U='U', A_D='D', A_L='L', A_R='R' };
static int arrow_dir(int code){
    // fyzicke klavesy 2(nahoru),8(dolu),4(vlevo),6(vpravo) v portrait; podle rot prehodit
    int phys;                       // 0=up 1=down 2=left 3=right (portrait vyznam)
    if (code==SC_2) phys=0; else if (code==SC_8) phys=1; else if (code==SC_4) phys=2; else if (code==SC_6) phys=3; else return 0;
    // mapovani portrait->vizualni dle rot (1=portrait base)
    static const char M[4][4] = {
        // rot0 lezato: fyz up->? ... odvozeno z blit: rot0 je portrait otocene +270
        {A_L,A_R,A_D,A_U},   // rot0
        {A_U,A_D,A_L,A_R},   // rot1 portrait (base)
        {A_R,A_L,A_U,A_D},   // rot2 lezato (default)
        {A_D,A_U,A_R,A_L},   // rot3 portrait obr.
    };
    return M[g_rot][phys];
}

// ---------- panel ----------
#define MAXE 1024
#define PATHMAX 512
typedef struct { char name[128]; char isdir; long size; } Ent;
typedef struct { char dir[PATHMAX]; Ent e[MAXE]; int n,cur,top; } Panel;
static Panel g_pL,g_pR;
static int g_active=0;

static int ent_cmp(const void *a,const void *b){
    const Ent *x=a,*y=b;
    if (x->isdir!=y->isdir) return y->isdir-x->isdir;
    return strcasecmp(x->name,y->name);
}
static int is_img(const char *n){
    const char *d=strrchr(n,'.'); if(!d) return 0;
    return !strcasecmp(d,".jpg")||!strcasecmp(d,".jpeg")||!strcasecmp(d,".png")||
           !strcasecmp(d,".bmp")||!strcasecmp(d,".gif");
}
static void panel_load(Panel *p){
    p->n=0; p->cur=0; p->top=0;
    DIR *d=opendir(p->dir);
    if (strcmp(p->dir,"/")){ strcpy(p->e[0].name,".."); p->e[0].isdir=1; p->e[0].size=0; p->n=1; }
    if (d){
        struct dirent *de;
        while ((de=readdir(d)) && p->n<MAXE){
            if (de->d_name[0]=='.') continue;
            char full[PATHMAX]; snprintf(full,sizeof full,"%s/%s",strcmp(p->dir,"/")?p->dir:"",de->d_name);
            int isdir=0; long sz=0;
            DIR *t=opendir(full); if (t){ isdir=1; closedir(t); }
            else { FILE *f=fopen(full,"rb"); if(f){ fseek(f,0,SEEK_END); sz=ftell(f); fclose(f);} }
            snprintf(p->e[p->n].name,sizeof p->e[0].name,"%s",de->d_name);
            p->e[p->n].isdir=isdir; p->e[p->n].size=sz; p->n++;
        }
        closedir(d);
    }
    int skip=(p->n && !strcmp(p->e[0].name,".."))?1:0;
    qsort(p->e+skip,p->n-skip,sizeof(Ent),ent_cmp);
}
static void panel_updir(Panel *p){
    char *sl=strrchr(p->dir,'/');
    if (sl){ if (sl==p->dir) p->dir[1]=0; else *sl=0; }
    panel_load(p);
}
static void panel_enter(Panel *p){
    if (!p->n) return; Ent *e=&p->e[p->cur];
    if (!strcmp(e->name,"..")){ panel_updir(p); return; }
    if (e->isdir){ char nd[PATHMAX]; snprintf(nd,sizeof nd,"%s/%s",strcmp(p->dir,"/")?p->dir:"",e->name);
        snprintf(p->dir,sizeof p->dir,"%s",nd); panel_load(p); }
}
static void panel_path(Panel *p,char *out,int n){ snprintf(out,n,"%s/%s",strcmp(p->dir,"/")?p->dir:"",p->e[p->cur].name); }

// ---------- obrazek fullscreen ----------
static void show_image(const char *path){
    long sz=0; FILE *f=fopen(path,"rb"); if(!f) return;
    fseek(f,0,SEEK_END); sz=ftell(f); fseek(f,0,SEEK_SET);
    unsigned char *buf=malloc(sz); if(!buf){fclose(f);return;}
    if (fread(buf,1,sz,f)!=(size_t)sz){ free(buf); fclose(f); return; } fclose(f);
    int w,h,c; unsigned char *img=stbi_load_from_memory(buf,sz,&w,&h,&c,3); free(buf);
    cv_clear(RGB(0,0,0));
    if (!img){ cv_text(4,VH/2,"nelze zobrazit (format?)",RGB(255,120,120),VW/8-1); present(); key_wait(); return; }
    int vw=VW,vh=VH, dw=vw, dh=h*vw/w; if (dh>vh){ dh=vh; dw=w*vh/h; }
    int ox=(vw-dw)/2, oy=(vh-dh)/2;
    for (int y=0;y<dh;y++){ int sy=y*h/dh; const unsigned char *row=img+(long)sy*w*3;
        for (int x=0;x<dw;x++){ int sx=x*w/dw; const unsigned char *p=row+sx*3;
            g_cv[(oy+y)*vw+ox+x]=RGB(p[0],p[1],p[2]); } }
    stbi_image_free(img);
    present(); key_wait();
}

static void draw_all(void);
// ---------- textovy prohlizec (F3 na ne-obrazku) ----------
static void text_view(const char *path){
    FILE *f=fopen(path,"rb"); if(!f) return;
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    if (sz>512*1024) sz=512*1024;
    char *buf=malloc(sz+1); if(!buf){fclose(f);return;}
    sz=fread(buf,1,sz,f); buf[sz]=0; fclose(f);
    int top=0;                         // prvni zobrazena radka (po zalomeni)
    for (;;){
        int vw=VW,vh=VH,cols=vw/8-1,rows=(vh-12)/9;
        cv_clear(RGB(0,0,20)); cv_fill(0,0,vw,10,C_HDR);
        const char *nm=strrchr(path,'/'); cv_text(2,1,nm?nm+1:path,C_SELTX,cols);
        // vykresli od radky 'top' (radky = zalomeni na cols nebo \n)
        int li=0,y=12,drawn=0; const char *s=buf;
        while (*s && drawn<rows){
            char line[128]; int n=0;
            while (*s && *s!='\n' && n<cols && n<127){ char c=*s++; line[n++]=(c=='\t')?' ':(c>=32&&c<127?c:'.'); }
            if (*s=='\n') s++;
            else if (n==cols) { /* pokracuje dalsi radka */ }
            line[n]=0;
            if (li>=top){ cv_text(2,y,line,C_TXT,cols); y+=9; drawn++; }
            li++;
        }
        cv_text(2,vh-9,"2/8 rad 4/6 strana  X zpet",C_FKTX,cols); present();
        int k=key_wait();
        if (k==SC_ESC||k==SC_ENTER) break;
        int a=arrow_dir(k);
        if (a==A_U && top>0) top--;
        else if (a==A_D) top++;
        else if (a==A_L){ top-=rows; if(top<0)top=0; }
        else if (a==A_R) top+=rows;
    }
    free(buf); draw_all();
}
// ---------- hex prohlizec (F4 Edit, zatim read-only) ----------
static void hex_view(const char *path){
    FILE *f=fopen(path,"rb"); if(!f) return;
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    unsigned char *buf=malloc(sz>0?sz:1); long n=buf?fread(buf,1,sz,f):0; fclose(f);
    if(!buf) return;
    long top=0;                        // offset prvniho zobrazeneho radku
    for (;;){
        int vw=VW,vh=VH,cols=vw/8,rows=(vh-22)/9;
        int bpr=(cols-7)/4; if(bpr<4)bpr=4; if(bpr>16)bpr=16;
        cv_clear(RGB(0,0,20)); cv_fill(0,0,vw,10,C_HDR);
        const char *nm=strrchr(path,'/'); char hd[48]; snprintf(hd,sizeof hd,"HEX %s (%ld B)",nm?nm+1:path,n);
        cv_text(2,1,hd,C_SELTX,cols-1);
        int y=12;
        for (int r=0;r<rows;r++){
            long off=top+(long)r*bpr; if(off>=n) break;
            char line[160]; int p=0; p+=snprintf(line+p,sizeof line-p,"%06lX ",off);
            for (int i=0;i<bpr;i++){ if(off+i<n) p+=snprintf(line+p,sizeof line-p,"%02X ",buf[off+i]); else p+=snprintf(line+p,sizeof line-p,"   "); }
            for (int i=0;i<bpr && off+i<n;i++){ unsigned char c=buf[off+i]; line[p++]=(c>=32&&c<127)?c:'.'; }
            line[p]=0; cv_text(2,y,line,C_TXT,cols); y+=9;
        }
        cv_text(2,vh-9,"2/8 rad 4/6 strana  X zpet",C_FKTX,cols); present();
        int k=key_wait();
        if (k==SC_ESC||k==SC_ENTER) break;
        int a=arrow_dir(k);
        if (a==A_U && top>=bpr) top-=bpr;
        else if (a==A_D && top+(long)rows*bpr<n) top+=bpr;
        else if (a==A_L){ top-=(long)rows*bpr; if(top<0)top=0; }
        else if (a==A_R){ if(top+(long)rows*bpr<n) top+=(long)rows*bpr; }
    }
    free(buf); draw_all();
}
static void view_file(Panel *p){
    if (!p->n) return; Ent *e=&p->e[p->cur]; if (e->isdir) return;
    char pp[PATHMAX]; panel_path(p,pp,sizeof pp);
    if (is_img(e->name)) show_image(pp); else text_view(pp);
}

// ---------- kresleni UI ----------
static const char *FK[10]={"Lpan","Ppan","View","Edit","Copy","Move","MkDir","Del","FTP","Konec"};
static void draw_fbar(void){
    int vw=VW; int bw=vw/ (PORTRAIT?5:10);   // portrait: 5 klaves na radek by bylo tesne; dame kompakt
    cv_fill(0,VH-10,vw,10,C_FKEY);
    int shown = PORTRAIT?10:10;
    int cw=vw/shown;
    for (int i=0;i<shown;i++){ int x=i*cw; char n[3]; snprintf(n,sizeof n,"%d",(i+1)%10);
        cv_text(x+1,VH-9,n,C_SELTX,1); if(cw>=28) cv_text(x+9,VH-9,FK[i],C_FKTX,(cw-9)/8); }
}
static void draw_panel(Panel *p,int x0,int w,int active){
    cv_fill(x0,0,w,VH-10,C_PANEL);
    cv_fill(x0,0,w,10,active?C_ACT:C_HDR);
    const char *dd=p->dir; int ml=w/8-1; if ((int)strlen(dd)>ml) dd+=strlen(dd)-ml;
    cv_text(x0+2,1,dd,active?RGB(0,0,0):C_TXT,ml);
    int rows=(VH-10-11)/9;
    if (p->cur<p->top) p->top=p->cur;
    if (p->cur>=p->top+rows) p->top=p->cur-rows+1;
    for (int i=0;i<rows && p->top+i<p->n;i++){
        int idx=p->top+i,y=12+i*9,sel=(idx==p->cur && active);
        if (sel) cv_fill(x0,y-1,w,9,C_SEL);
        Ent *e=&p->e[idx];
        color_t col=sel?C_SELTX:(e->isdir?C_DIR:C_TXT);
        cv_text(x0+2,y,(e->isdir&&strcmp(e->name,".."))?"/":" ",col,1);
        cv_text(x0+10,y,e->name,col,(w-12)/8);
    }
}
static void draw_all(void){
    cv_clear(C_BG);
    if (!PORTRAIT){
        int pw=(VW-2)/2;
        draw_panel(&g_pL,0,pw,g_active==0);
        draw_panel(&g_pR,pw+2,VW-pw-2,g_active==1);
    } else {
        draw_panel(g_active?&g_pR:&g_pL,0,VW,1);
    }
    draw_fbar();
    present();
}
static void msg(const char *s){
    int vw=VW; cv_fill(10,VH/2-18,vw-20,34,RGB(20,20,30)); cv_fill(10,VH/2-18,vw-20,2,RGB(120,120,160));
    cv_text(18,VH/2-6,s,C_SELTX,(vw-28)/8); present();
}

static int copy_file(const char *src,const char *dst){
    FILE *in=fopen(src,"rb"); if(!in) return -1;
    FILE *out=fopen(dst,"wb"); if(!out){ fclose(in); return -1; }
    char b[8192]; size_t n; int ok=1;
    while ((n=fread(b,1,sizeof b,in))>0) if (fwrite(b,1,n,out)!=n){ ok=0; break; }
    fclose(in); fclose(out); return ok?0:-1;
}
static void do_copy(void){
    if (PORTRAIT){ msg("Copy: jen na lezato (2 panely)"); key_wait(); return; }
    Panel *s=g_active?&g_pR:&g_pL,*d=g_active?&g_pL:&g_pR;
    if (!s->n) return; Ent *e=&s->e[s->cur];
    if (e->isdir){ msg("Copy: slozky zatim ne"); key_wait(); return; }
    char src[PATHMAX],dst[PATHMAX]; panel_path(s,src,sizeof src);
    snprintf(dst,sizeof dst,"%s/%s",strcmp(d->dir,"/")?d->dir:"",e->name);
    msg("kopiruji..."); int r=copy_file(src,dst);
    msg(r?"CHYBA kopirovani":"zkopirovano"); key_wait(); panel_load(d);
}
static void do_delete(void){
    Panel *s=g_active?&g_pR:&g_pL; if(!s->n) return; Ent *e=&s->e[s->cur];
    if (!strcmp(e->name,"..")) return;
    char p[PATHMAX]; panel_path(s,p,sizeof p);
    char q[80]; snprintf(q,sizeof q,"Smazat %s? zel=ano X=ne",e->name); msg(q);
    if (key_wait()!=SC_ENTER) return;
    int r=e->isdir?rmdir(p):unlink(p);
    msg(r?"nelze smazat":"smazano"); key_wait(); panel_load(s);
}

static void show_help(void){
    static const char *H[] = {
        "FILE MANAGER - HELP",
        "",
        "Arrows 2/8 : move up / down",
        "Arrows 4/6 : switch panel (landscape)",
        "             page up/down (portrait)",
        "GREEN      : open folder / open file",
        "YELLOW <   : go up (..)",
        "ALPHA      : rotate 90 (2 panels <-> 1)",
        "RED X      : quit",
        "",
        "FUNC + key (F-keys):",
        " 1 left panel   2 right panel",
        " 3 View (img/text)  4 Edit (hex)",
        " 5 Copy (to other)",
        " 6 Move         7 MkDir",
        " 8 Delete       9 FTP",
        " 0 Quit     ALPHA this help",
        "",
        "press any key to close",
    };
    int nl=sizeof H/sizeof H[0];
    int vw=VW,vh=VH;
    int bw=vw-12, bh=nl*10+10, bx=6, by=(vh-bh)/2; if(by<2)by=2;
    cv_fill(bx,by,bw,bh,RGB(20,20,40));
    cv_fill(bx,by,bw,12,C_HDR);
    cv_fill(bx,by,2,bh,RGB(120,120,180)); cv_fill(bx+bw-2,by,2,bh,RGB(120,120,180));
    cv_fill(bx,by,bw,2,RGB(120,120,180)); cv_fill(bx,by+bh-2,bw,2,RGB(120,120,180));
    for (int i=0;i<nl;i++) cv_text(bx+6,by+6+i*10,H[i],i==0?C_SELTX:C_TXT,(bw-10)/8);
    present(); key_wait(); draw_all();
}
static void cfg_load(void){
    strcpy(g_pL.dir,START_DIR); strcpy(g_pR.dir,"/mnt/sdcard");
    FILE *f=fopen(CFG,"r"); if(!f) return;
    char l[PATHMAX];
    if (fgets(l,sizeof l,f)){ l[strcspn(l,"\r\n")]=0; if(l[0]) snprintf(g_pL.dir,sizeof g_pL.dir,"%s",l); }
    if (fgets(l,sizeof l,f)){ l[strcspn(l,"\r\n")]=0; if(l[0]) snprintf(g_pR.dir,sizeof g_pR.dir,"%s",l); }
    if (fgets(l,sizeof l,f)){ int r=atoi(l); if(r>=0&&r<=3) g_rot=r; }
    fclose(f);
}
static void cfg_save(void){ FILE *f=fopen(CFG,"w"); if(!f) return; fprintf(f,"%s\n%s\n%d\n",g_pL.dir,g_pR.dir,g_rot); fclose(f); }

void _init(void){
    int fd=open(FB_PATH,O_RDWR); if (fd<0) return;
    g_fb=mmap(0,SW*SH*2,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if (g_fb==MAP_FAILED){ close(fd); return; }
    g_kfd=open("/dev/keypad",O_RDONLY|O_NONBLOCK);
    cfg_load();
    panel_load(&g_pL); panel_load(&g_pR);
    if (PORTRAIT) g_active=0;
    draw_all();

    int func=0;
    for (;;){
        int k=key_get();
        if (k){
            Panel *p=g_active?&g_pR:&g_pL;
            if (func){
                func=0;
                if (k==SC_ALPHA){ show_help(); continue; }      // FUNC+ALPHA = napoveda
                int fn=(k>=SC_1&&k<=SC_9)?(k-SC_1+1):(k==SC_0?10:0);
                if (fn==1){ g_active=0; }
                else if (fn==2){ if(!PORTRAIT) g_active=1; }
                else if (fn==3){ view_file(p); }
                else if (fn==4){ if(p->n && !p->e[p->cur].isdir){ char pp[PATHMAX]; panel_path(p,pp,sizeof pp); hex_view(pp);} }
                else if (fn==5){ do_copy(); }
                else if (fn==6){ msg("Move: brzy"); key_wait(); }
                else if (fn==7){ msg("MkDir: brzy"); key_wait(); }
                else if (fn==8){ do_delete(); }
                else if (fn==9){ msg("FTP: brzy (F9)"); key_wait(); }
                else if (fn==10){ break; }
                draw_all();
            } else if (k==SC_FUNC){ func=1; }
            else if (k==SC_ALPHA){ g_rot=(g_rot+1)&3; if(PORTRAIT)g_active=0; draw_all(); }   // otocit 90 st.
            else if (k==SC_ENTER){ if(p->n){ Ent *e=&p->e[p->cur]; if(e->isdir) panel_enter(p); else view_file(p);} draw_all(); }
            else if (k==SC_YEL){ panel_updir(p); draw_all(); }
            else if (k==SC_ESC){ break; }
            else {
                int a=arrow_dir(k);
                int rows=(VH-23)/9;
                if (a==A_U){ if(p->cur>0)p->cur--; }
                else if (a==A_D){ if(p->cur<p->n-1)p->cur++; }
                else if (a==A_L){ if(!PORTRAIT) g_active=0; else { p->cur-=rows; if(p->cur<0)p->cur=0; } }
                else if (a==A_R){ if(!PORTRAIT) g_active=1; else { p->cur+=rows; if(p->cur>p->n-1)p->cur=p->n-1; } }
                if (a) draw_all();
            }
        }
        usleep(15000);
    }
    cfg_save();
    if (g_kfd>=0) close(g_kfd);
    cv_clear(RGB(0,0,0)); present();
    munmap(g_fb,SW*SH*2); close(fd);
}
int main(void){ _init(); return 0; }
