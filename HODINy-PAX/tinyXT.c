#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/mman.h>
#include <unistd.h>
#include <SDL.h>

#define FRAMEBUFFER_DEV "/dev/fb"
#define SCREEN_WIDTH 240
#define SCREEN_HEIGHT 320

int _init() {
    // Otevření framebufferu
    int fbfd = open(FRAMEBUFFER_DEV, O_RDWR);
    if (fbfd == -1) {
        perror("Nelze otevřít framebuffer");
        return 1;
    }

    // Získání informací o framebufferu
    struct fb_var_screeninfo vinfo;
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo)) {
        perror("Nelze získat informace o framebufferu");
        close(fbfd);
        return 1;
    }

    // Ověření, zda framebuffer má požadované rozměry (240x320) a formát pixelů (RGB565)
    if (vinfo.xres_virtual != SCREEN_WIDTH || vinfo.yres_virtual != SCREEN_HEIGHT ||
        vinfo.bits_per_pixel != 16 || vinfo.red.offset != 11 || vinfo.green.offset != 5 || vinfo.blue.offset != 0) {
        fprintf(stderr, "Framebuffer nemá očekávané parametry (240x320 RGB565)\n");
        close(fbfd);
        return 1;
    }

    // Inicializace SDL
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "Chyba při inicializaci SDL: %s\n", SDL_GetError());
        close(fbfd);
        return 1;
    }

    // Vytvoření SDL okna s rozměry 240x320
    SDL_Window *window = SDL_CreateWindow("Framebuffer Window",
                                          SDL_WINDOWPOS_UNDEFINED,
                                          SDL_WINDOWPOS_UNDEFINED,
                                          SCREEN_WIDTH, SCREEN_HEIGHT,
                                          SDL_WINDOW_SHOWN);
    if (!window) {
        fprintf(stderr, "Chyba: Nelze vytvořit SDL okno: %s\n", SDL_GetError());
        close(fbfd);
        SDL_Quit();
        return 1;
    }

    // Vytvoření SDL rendereru, který bude vykreslovat přímo na framebuffer
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if (!renderer) {
        fprintf(stderr, "Chyba: Nelze vytvořit SDL renderer: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        close(fbfd);
        SDL_Quit();
        return 1;
    }

    // Nastavení formátu pixelů na RGB565 (16-bit)
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    SDL_RenderSetLogicalSize(renderer, SCREEN_WIDTH, SCREEN_HEIGHT);

    // Hlavní smyčka pro zpracování událostí
    SDL_Event event;
    int running = 1;

    while (running) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = 0;
            }
        }

        // Vyčištění rendereru (výchozí černá barva)
        SDL_RenderClear(renderer);

        // Zde byste přidali svůj vlastní kód pro vykreslování na framebuffer
        // Například:
        // SDL_SetRenderDrawColor(renderer, r, g, b, a);  // Nastavení barvy
        // SDL_RenderDrawPoint(renderer, x, y);           // Vykreslení bodu na souřadnicích (x, y)

        // Zobrazení vykreslených dat na obrazovce
        SDL_RenderPresent(renderer);
    }

    // Uvolnění SDL prostředků a uzavření framebufferu
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    close(fbfd);

    return 0;
}

