#include "kbd.h"
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/select.h>
#include <string.h>

#define TTY_PATH "/dev/tty0"

static struct termios old_termios;

int kbd_init(void)
{
    int fd = open(TTY_PATH, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        perror("[KBD] open tty0");
        return -1;
    }
    
    // Uložení starého nastavení termios
    if (tcgetattr(fd, &old_termios) == 0) {
        struct termios t = old_termios;
        t.c_lflag &= ~(ICANON | ECHO); // Nastavení Raw modu (nekanonický a bez echa)
        tcsetattr(fd, TCSANOW, &t);
    }
    printf("[KBD] Klávesnice inicializována.\n");
    return fd;
}

void kbd_close(int fd)
{
    if (fd >= 0) {
        // Obnovení původního nastavení termios
        tcsetattr(fd, TCSANOW, &old_termios);
        close(fd);
        printf("[KBD] Klávesnice uvolněna.\n");
    }
}

int kbd_read_char(int fd, char *out_c)
{
    if (fd < 0 || !out_c) return 0;

    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv = { .tv_sec = 0, .tv_usec = 20000 };

    int r = select(fd + 1, &set, NULL, NULL, &tv);
    if (r > 0 && FD_ISSET(fd, &set)) {
        char c;
        ssize_t n = read(fd, &c, 1);
        if (n == 1) {
            *out_c = c;
            return 1;
        }
    }
    return 0;
}
