// gnuboy_pax.c — gnuboy (rofl0r/gnuboy, GB/GBC) za libretro API se jmeny gnub_retro_*.
// Nahrazuje sys/ ovladac gnuboye (vid_*, pcm_*, joy_*, kb_*, ev_poll) + main.c (die).
// V Makefile se slinkuje s jadrem do gnuboy_all.o (ld -r) a vse krome gnub_retro_* se
// zlokalizuje -> globalni jmena gnuboye (cpu, hw, rom, fb, ...) nekoliduji s gpSP.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include <stdbool.h>
#include <setjmp.h>

#include "libretro.h"
#include "defs.h"
#include "regs.h"
#include "hw.h"
#include "cpu.h"
#include "lcd.h"
#include "rtc.h"
#include "sound.h"
#include "fb.h"
#include "pcm.h"
#include "rc.h"
#include "loader.h"

#define GNUB_SAVEDIR "/data/app/MAINAPP/lib/roms"   // .sav vedle her
#define GNUB_RATE    32000                           // = SND_RATE v gba.c -> bez prevzorkovani

void init_exports(void);
void emu_reset(void);
void emu_step(void);
void lcd_begin(void);
void loader_unload(void);
void rtc_save(void);

static retro_environment_t        env_cb;
static retro_video_refresh_t      video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t         input_poll_cb;
static retro_input_state_t        input_state_cb;

static jmp_buf die_jmp;
static int     die_armed;
static int     loaded;

// ---------------- sys/ ovladac ----------------
struct fb fb;
struct pcm pcm;
static uint16_t scr[160 * 144];
static byte     sbuf[4096];
static int16_t  sout[sizeof sbuf];

rcvar_t vid_exports[] = { RCV_END };
rcvar_t joy_exports[] = { RCV_END };
rcvar_t pcm_exports[] = { RCV_END };

void vid_preinit(void){}
void vid_init(void){
    memset(&fb, 0, sizeof fb);
    fb.w = 160; fb.h = 144; fb.pelsize = 2; fb.pitch = 160 * 2;
    fb.ptr = (byte*)scr; fb.enabled = 1; fb.indexed = 0;
    fb.cc[0].r = 3; fb.cc[0].l = 11;   // RGB565
    fb.cc[1].r = 2; fb.cc[1].l = 5;
    fb.cc[2].r = 3; fb.cc[2].l = 0;
}
void vid_close(void){}
void vid_setpal(int i, int r, int g, int b){}
void vid_settitle(char *t){}
void vid_begin(void){}
void vid_end(void){ if (video_cb) video_cb(fb.enabled ? scr : NULL, 160, 144, 160 * 2); }

void pcm_init(void){ pcm.hz = GNUB_RATE; pcm.stereo = 1; pcm.buf = sbuf; pcm.len = sizeof sbuf; pcm.pos = 0; }
void pcm_close(void){}
void pcm_pause(int p){}
int pcm_submit(void){
    // gnuboy dava 8bit unsigned stereo -> int16
    int n = pcm.pos;
    for (int i = 0; i < n; i++) sout[i] = (int16_t)((sbuf[i] - 128) << 8);
    pcm.pos = 0;
    if (audio_batch_cb && n) audio_batch_cb(sout, n / 2);
    return 1;
}

void ev_poll(int w){}
void doevents(void){}                                   // main.c: vstup resi update_pad()
int load_rom_and_rc(char *rom){ return -1; }            // main.c: jen pro vestavene menu gnuboye
void joy_init(void){} void joy_poll(void){} void joy_close(void){}
void kb_init(void){}  void kb_poll(void){}  void kb_close(void){}

void die(char *fmt, ...){
    va_list ap;
    va_start(ap, fmt);
    printf("[gnuboy] die: ");
    vprintf(fmt, ap);
    va_end(ap);
    fflush(stdout);
    if (die_armed) longjmp(die_jmp, 1);
    abort();
}

// ---------------- libretro API ----------------
void gnub_retro_set_environment(retro_environment_t cb){ env_cb = cb; }
void gnub_retro_set_video_refresh(retro_video_refresh_t cb){ video_cb = cb; }
void gnub_retro_set_audio_sample(retro_audio_sample_t cb){}
void gnub_retro_set_audio_sample_batch(retro_audio_sample_batch_t cb){ audio_batch_cb = cb; }
void gnub_retro_set_input_poll(retro_input_poll_t cb){ input_poll_cb = cb; }
void gnub_retro_set_input_state(retro_input_state_t cb){ input_state_cb = cb; }

void gnub_retro_init(void){
    static int once;
    if (once) return;
    once = 1;
    init_exports();
    rc_command("set bootrom_dmg \"\"");
    rc_command("set bootrom_cgb \"\"");
    char cmd[300];                                  // GNUB_SAVEDIR v prostredi = host test
    snprintf(cmd, sizeof cmd, "set savedir \"%s\"", getenv("GNUB_SAVEDIR") ? getenv("GNUB_SAVEDIR") : GNUB_SAVEDIR);
    rc_command(cmd);
    vid_init();
    pcm_init();
}

void gnub_retro_deinit(void){}

bool gnub_retro_load_game(const struct retro_game_info *gi){
    if (!gi || !gi->path) return false;
    unsigned fmt = RETRO_PIXEL_FORMAT_RGB565;
    if (env_cb) env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt);
    die_armed = 1;
    if (setjmp(die_jmp)){ die_armed = 0; loaded = 0; return false; }
    if (loader_init(strdup(gi->path))){
        printf("[gnuboy] %s\n", loader_get_error() ? loader_get_error() : "rom_load selhal");
        die_armed = 0;
        return false;
    }
    emu_reset();
    vid_begin();
    lcd_begin();
    die_armed = 0;
    loaded = 1;
    return true;
}

void gnub_retro_unload_game(void){
    if (!loaded) return;
    sram_save();
    rtc_save();
    loader_unload();
    loaded = 0;
}

static void update_pad(void){
    static const struct { unsigned id; byte pad; } map[] = {
        { RETRO_DEVICE_ID_JOYPAD_RIGHT, PAD_RIGHT }, { RETRO_DEVICE_ID_JOYPAD_LEFT, PAD_LEFT },
        { RETRO_DEVICE_ID_JOYPAD_UP, PAD_UP },       { RETRO_DEVICE_ID_JOYPAD_DOWN, PAD_DOWN },
        { RETRO_DEVICE_ID_JOYPAD_A, PAD_A },         { RETRO_DEVICE_ID_JOYPAD_B, PAD_B },
        { RETRO_DEVICE_ID_JOYPAD_SELECT, PAD_SELECT }, { RETRO_DEVICE_ID_JOYPAD_START, PAD_START },
    };
    if (input_poll_cb) input_poll_cb();
    if (!input_state_cb) return;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++){
        int st = input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, map[i].id) != 0;
        if (st != !!(hw.pad & map[i].pad)) pad_set(map[i].pad, st);
    }
}

// jeden snimek = telo smycky emu_run() z emu.c, bez cekani (tempo drzi frontend)
void gnub_retro_run(void){
    if (!loaded) return;
    update_pad();
    die_armed = 1;
    if (setjmp(die_jmp)){ die_armed = 0; loaded = 0; return; }
    cpu_emulate(2280);
    while (R_LY > 0 && R_LY < 144) emu_step();
    vid_end();
    rtc_tick();
    sound_mix();
    pcm_submit();
    vid_begin();
    if (!(R_LCDC & 0x80)) cpu_emulate(32832);
    while (R_LY > 0) emu_step();
    die_armed = 0;
}

void gnub_retro_get_system_av_info(struct retro_system_av_info *av){
    memset(av, 0, sizeof *av);
    av->geometry.base_width = av->geometry.max_width = 160;
    av->geometry.base_height = av->geometry.max_height = 144;
    av->geometry.aspect_ratio = 160.0f / 144.0f;
    av->timing.fps = 4194304.0 / 70224.0;
    av->timing.sample_rate = GNUB_RATE;
}
