// Nativni test uvodni obrazovky: gcc -O2 hosttest_home.c -lm && ./a.out [epoch] [cifernik] [vystup.ppm]
// vystup v logicke orientaci 240x320 (cifernik 0..3, viz FACE_COUNT)
#define _init hodiny_entry
#include "hodiny.c"

int main(int argc,char **argv) {
    color_t *buf = (color_t *)malloc(SCREEN_WIDTH * SCREEN_HEIGHT * BPP);
    time_t now = (argc > 1) ? (time_t)atol(argv[1]) : time(NULL);
    if (argc > 2) g_face = atoi(argv[2]);
    g_frac = 0.5f;
    render_frame(buf,0,now);
    FILE *f = fopen(argc > 3 ? argv[3] : "home.ppm","wb");
    fprintf(f,"P6 240 320 255\n");
    for (int y = 0; y < 320; y++)
        for (int x = 0; x < 240; x++) {
            int idx = x * SCREEN_WIDTH - y;
            color_t c = (idx >= 0) ? buf[idx] : 0xFFFF;
            unsigned char p[3] = { (c >> 8) & 0xF8, (c >> 3) & 0xFC, (c << 3) & 0xF8 };
            fwrite(p,1,3,f);
        }
    fclose(f);
    return 0;
}
