#define _GNU_SOURCE
// baseinfo.c - precte identifikaci docku (base) pres OsBaseInfo -> /tmp/baseinfo.xml
// Read-only. Forkne potomka, ktery az ~90 s ceka na navazani base (po bootu to chvili trva)
// a zkousi vic postupu (Open->Check->Info i jen Info). Nic se do base nezapisuje.
// Spousti se pres autorun.flag="so/baseinfo.so". Build:
//   arm-linux-gnueabi-gcc -shared -nostartfiles -fPIC -fno-stack-protector -U_FORTIFY_SOURCE -o baseinfo.so baseinfo.c
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <link.h>
#include <elf.h>

#define OUT "/tmp/baseinfo.xml"
#define LOGF OUT".log"
#define LOG(...) do{ FILE*_f=fopen(LOGF,"a"); if(_f){fprintf(_f,__VA_ARGS__);fputc('\n',_f);fclose(_f);} }while(0)

struct dlfind { const char *lib, *sym; void *addr; };
static int dlfind_cb(struct dl_phdr_info *info, size_t size, void *arg){
    (void)size; struct dlfind *q = arg;
    if (!info->dlpi_name || !strstr(info->dlpi_name, q->lib)) return 0;
    uintptr_t base = info->dlpi_addr; const ElfW(Dyn) *dyn = NULL;
    for (int i = 0; i < info->dlpi_phnum; i++)
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) dyn = (const ElfW(Dyn)*)(base + info->dlpi_phdr[i].p_vaddr);
    if (!dyn) return 0;
    uintptr_t hash=0, symtab=0, strtab=0;
    for (const ElfW(Dyn)*d=dyn; d->d_tag!=DT_NULL; d++){
        if(d->d_tag==DT_HASH)hash=d->d_un.d_ptr; if(d->d_tag==DT_SYMTAB)symtab=d->d_un.d_ptr; if(d->d_tag==DT_STRTAB)strtab=d->d_un.d_ptr; }
    if(!hash||!symtab||!strtab) return 0;
    if(hash<base)hash+=base; if(symtab<base)symtab+=base; if(strtab<base)strtab+=base;
    unsigned nsym=((const uint32_t*)hash)[1]; const ElfW(Sym)*st=(const ElfW(Sym)*)symtab;
    for(unsigned i=1;i<nsym;i++)
        if(st[i].st_shndx!=SHN_UNDEF && st[i].st_value && !strcmp((const char*)strtab+st[i].st_name,q->sym)){
            q->addr=(void*)(base+st[i].st_value); return 1; }
    return 0;
}
static void *dl_find(const char *lib, const char *sym){ struct dlfind q={lib,sym,NULL}; dl_iterate_phdr(dlfind_cb,&q); return q.addr; }

static int base_online(void){ char b[8]={0}; int fd=open("/sys/devices/platform/misc/base_status/online",O_RDONLY); if(fd<0)return -1; int n=read(fd,b,7); close(fd); return (n>0&&b[0]=='1')?1:0; }
static void save(const char *buf,int onb,int ro,int rc,int ri){
    FILE*f=fopen(OUT,"wb"); if(!f)return;
    fprintf(f,"<!-- OnBase=%d Open=%d Check=%d Info=%d len=%d -->\n",onb,ro,rc,ri,(int)strlen(buf));
    if(strlen(buf)) fwrite(buf,1,strlen(buf),f);
    fclose(f);
}

static void worker(void){
    void *(*p_dlopen)(const char*,int) = (void*(*)(const char*,int))dl_find("libdl","dlopen");
    void *(*p_dlsym)(void*,const char*) = (void*(*)(void*,const char*))dl_find("libdl","dlsym");
    if(!p_dlopen||!p_dlsym){ LOG("libdl nenalezena"); return; }
    void *h = p_dlopen("/usr/lib/libosal.so", 1);
    if(!h){ LOG("libosal nenactena"); return; }
    int (*OsOnBase)(void)      = (int(*)(void))p_dlsym(h,"OsOnBase");
    int (*OsBaseOpen)(void)    = (int(*)(void))p_dlsym(h,"OsBaseOpen");
    int (*OsBaseCheck)(void)   = (int(*)(void))p_dlsym(h,"OsBaseCheck");
    int (*OsBaseInfo)(void*,int)= (int(*)(void*,int))p_dlsym(h,"OsBaseInfo");
    int (*OsBaseClose)(void)   = (int(*)(void))p_dlsym(h,"OsBaseClose");
    int (*OsBaseScan)(void*,void*,void*) = (int(*)(void*,void*,void*))p_dlsym(h,"OsBaseScan");
    if(!OsBaseOpen||!OsBaseInfo){ LOG("chybi OsBaseOpen/OsBaseInfo"); return; }
    LOG("worker start, cekam na base...");
    static char buf[0x1000];
    for(int t=0; t<180; t++){                 // ~90 s (180 x 500 ms)
        int onl = base_online();
        int onb = OsOnBase?OsOnBase():0;
        int ro  = OsBaseOpen();
        int rc  = OsBaseCheck?OsBaseCheck():-999;
        memset(buf,0,sizeof buf);
        int ri  = OsBaseInfo(buf,sizeof buf);
        if(t==0 || ri>=0 || (t%10)==0) LOG("t=%d online=%d OnBase=%d Open=%d Check=%d Info=%d len=%d",t,onl,onb,ro,rc,ri,(int)strlen(buf));
        if(ri>=0 && strlen(buf)>0){ save(buf,onb,ro,rc,ri); LOG("HOTOVO t=%d len=%d",t,(int)strlen(buf)); if(OsBaseClose)OsBaseClose(); return; }
        // zkus jeste scan+check+info kdyz open prosel ale info ne
        if(ro==0 && OsBaseScan){ OsBaseScan(0,0,0); rc=OsBaseCheck?OsBaseCheck():-999; memset(buf,0,sizeof buf); ri=OsBaseInfo(buf,sizeof buf);
            if(ri>=0&&strlen(buf)>0){ save(buf,onb,ro,rc,ri); LOG("HOTOVO(scan) t=%d len=%d",t,(int)strlen(buf)); if(OsBaseClose)OsBaseClose(); return; } }
        if(OsBaseClose) OsBaseClose();
        usleep(500000);
    }
    save(buf,-1,-1,-1,-1); LOG("vyprselo bez uspechu");
}

static int have_handset_sock(void){ int fd=open("/tmp/handset_server",O_RDONLY); if(fd>=0){close(fd);return 1;} return access("/tmp/handset_server",F_OK)==0; }

int _init(void){
    unlink(OUT); unlink(LOGF);
    // base-support demon (handset) na hodinovem firmwaru nebezi -> bez nej base API vraci -1015.
    // /dev/ttyAMA3 i /dev/binder jsou 0666, takze ho spustime pod uid MAINAPP (bez rootu).
    LOG("_init: handset_sock=%d -> %s", have_handset_sock(), have_handset_sock()?"uz bezi":"spoustim handset");
    if(!have_handset_sock()){
        pid_t hp=fork();
        if(hp==0){ setsid(); for(int fd=0; fd<64; fd++) close(fd);
            open("/dev/null",O_RDWR); dup(0); dup(0);
            execl("/usr/bin/handset","handset",(char*)0);
            _exit(127); }
    }
    pid_t pid = fork();
    if(pid==0){ setsid(); for(int fd=3; fd<64; fd++) close(fd); worker(); _exit(0); }
    return 0;   // rodic (hodiny) pokracuje hned
}
int main(void){ return _init(); }
