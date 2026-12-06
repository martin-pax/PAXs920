#include "system.h"
#include "../cpu/core.h"
#include "graphic.h"
#include "rom.h"
#include "def.h"
#include <time.h>
#include <unistd.h>
#include <termios.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sys/timeb.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <errno.h>
#include <stdarg.h>
#include <memory.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <sys/select.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <pty.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <sys/select.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <linux/input.h>
#include <termios.h>

static volatile int button = 0;
static volatile u8 B_state = 1;
static volatile u8 BA_state = 1;

static struct termios orig_term;
static int stdin_raw = 0;

volatile int keypressed;

static void set_stdin_raw(int enable) {
    if (enable && !stdin_raw) {
        struct termios t;
        tcgetattr(STDIN_FILENO, &orig_term);
        t = orig_term;
        t.c_lflag &= ~(ICANON | ECHO);
        t.c_cc[VMIN] = 0;
        t.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &t);
        int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
        fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);
        stdin_raw = 1;
    } else if (!enable && stdin_raw) {
        tcsetattr(STDIN_FILENO, TCSANOW, &orig_term);
        int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
        fcntl(STDIN_FILENO, F_SETFL, flags & ~O_NONBLOCK);
        stdin_raw = 0;
    }
}

static void poll_keyboard(void) {

    int c = keypressed;
    if (c != 0) {
        //char c = fgetc ( filePointer );
        printf("INKEY code: %d \n", c);
        fflush(stdout); 
        if (c >= 2 && c <= 9 ) {
            button = (int)(c - 1);
        } else if (c == 28) {
            BA_state = !BA_state;
        } else if (c == 69 ) {
            B_state = !B_state;
        } else if (c == 102 ) {
            set_stdin_raw(0);
            _exit(0);
        }
    }
}

u32 get_buttons() { poll_keyboard(); return (u32)button; }

u8 readK(u8 io_S) {
    if ((button == 5) && (io_S == 4)) return 8;
    else if ((button == 6) && (io_S == 4)) return 4;
    else if ((button == 7) && (io_S == 4)) return 2;
    else if ((button == 8) && (io_S == 4)) return 1;
    else if ((button == 1) && (io_S == 8)) return 8;
    else if ((button == 2) && (io_S == 8)) return 4;
    else if ((button == 3) && (io_S == 8)) return 2;
    else if ((button == 4) && (io_S == 8)) return 1;
    else return 0;
}

void writeR(u8 data) { (void)data; }
u8 readB()  { return B_state; }
u8 readBA() { return BA_state; }

int system_run(int clock_cycles) {

    extern int m_icount;

    extern int m_clk_div;
    extern void device_run(void);
    extern bool m_k_active;  // Declared as bool in core.h
 
    m_k_active = (get_buttons() != 0);

    m_icount += (clock_cycles / 2);

    device_run();

    return m_icount * m_clk_div;

}

 /*
int system_run(int clock_cycles) {
    extern int m_icount;
    extern int m_clk_div;
    extern void device_run(void);
    extern int m_k_active;
    m_k_active = (get_buttons() != 0);
    m_icount += (clock_cycles / 2);
    device_run();
    return m_icount * m_clk_div;
}*/

static void cleanup_stdin(void) {
    set_stdin_raw(0);
}

int init(int argc, char **argv) {
    (void)argc; (void)argv;
    set_stdin_raw(1);
    atexit(cleanup_stdin); // best-effort
    return 0;
}
