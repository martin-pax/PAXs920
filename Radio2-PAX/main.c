#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "ui.h"
#include "audio.h"
#include "kbd.h"
#include "fb.h"

// ================================================================
// GLOBÁLNÍ PROMĚNNÉ (DEFINOVÁNO ZDE, EXTERN JINDE)
// ================================================================
int g_fb_fd = -1;
color_t *g_fbp = NULL; 
color_t *g_ui_buffer = NULL;

int g_tty_fd = -1;
int g_dsp_fd = -1;
int g_socket_fd = -1;
int g_volume_percent = 100; // Sdílená hlasitost

// --- Hlavní inicializační a spouštěcí funkce (volá ji client.py) ---
void _init(void)
{
    printf("[RADIO] Start: Modularizovany kod.\n");
    fflush(stdout);
    
    // 1. Inicializace UI a Klávesnice
    g_fbp = fb_init(&g_fb_fd); // Funkce z fb.c
    if (!g_fbp) goto CLEANUP_APP;
    
    // Alokace UI bufferu 
    g_ui_buffer = (color_t *)malloc(SCREEN_WIDTH * SCREEN_HEIGHT * sizeof(color_t));
    if (!g_ui_buffer) {
        perror("[MAIN] malloc g_ui_buffer");
        goto CLEANUP_APP;
    }
    
    g_tty_fd = kbd_init(); // Funkce z kbd.c
    if (g_tty_fd < 0) goto CLEANUP_APP;

    printf("[APP] Spouštím hlavní Rádio/UI smyčku.\n");
    fflush(stdout);
    
    // 2. Spuštění hlavní smyčky (funkce z audio.c)
    run_radio(); 
    
    // 3. Čištění při ukončení
    printf("\n--- Koncime a cistime zdroje ---\n");
    fflush(stdout);

CLEANUP_APP:
    if (g_tty_fd >= 0) kbd_close(g_tty_fd);
    if (g_ui_buffer) free(g_ui_buffer);
    if (g_fbp) fb_close(g_fbp, g_fb_fd);
}
