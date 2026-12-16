// sord_test.c - test jadra na PC: sord_test [cart|-] snimku out.ppm [klavesa_port klavesa_bit od do]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sord_core.h"
static const unsigned PAL[16] = { 0x000000,0x000000,0x47B73B,0x7CCF6E,0x5D55E6,0x8076F1,0xED4B4B,0x6FC7F1,
                                  0xE05A4F,0xF0806A,0xC7C33F,0xD3CE6F,0x3BAF3B,0xB65BC9,0xCCCCCC,0xFFFFFF };
int main(int argc, char **argv){
    if (argc < 4){ fprintf(stderr, "pouziti: %s cart|- snimku out.ppm [port bit od do]\n", argv[0]); return 1; }
    sord_init(32000);
    if (strcmp(argv[1], "-") && !sord_load_cart(argv[1])){ fprintf(stderr, "cart nelze\n"); return 1; }
    int nf = atoi(argv[2]); short snd[640]; long en = 0;
    for (int f = 0; f < nf; f++){
        uint8_t rows[7] = {0};
        if (argc > 7 && f >= atoi(argv[6]) && f < atoi(argv[7])) rows[strtol(argv[4],0,16) - 0x30] |= 1 << atoi(argv[5]);
        sord_keys(rows);
        sord_frame();
        sord_audio(snd, 640);
        for (int i = 0; i < 640; i++) en += snd[i] < 0 ? -snd[i] : snd[i];
    }
    printf("audio energie %ld, border %d, cart %d B\n", en, sord_border(), sord_cart_size());
    FILE *o = fopen(argv[3], "wb"); fprintf(o, "P6\n256 192\n255\n");
    const uint8_t *v = sord_video();
    for (int i = 0; i < 256 * 192; i++){ unsigned c = PAL[v[i] & 15]; fputc(c >> 16, o); fputc(c >> 8 & 255, o); fputc(c & 255, o); }
    fclose(o); return 0;
}
