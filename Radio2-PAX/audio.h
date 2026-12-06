#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include "fb.h" // Pro BPP
#include "minimp3.h"

// Externí globální proměnné, které audio/síť potřebuje
extern int g_dsp_fd;
extern int g_socket_fd;
extern int g_tty_fd;
extern int g_volume_percent;
extern color_t *g_fbp; 
extern color_t *g_ui_buffer;

// Audio konstanty
#define HOST "ic2.smcdn.pl"
#define PORT 80
#define PATH "/4070-1.mp3"
#define INBUF_SIZE  8192
#define DSP_RATE    32000
#define DSP_CH      2       
#define AUDIO_USLEEP 1000

// Funkce pro DSP, síť a dekódování
int run_radio(void);
int connect_stream(void);

#endif /* AUDIO_H */
