#ifndef KBD_H
#define KBD_H

#include <unistd.h>
#include <termios.h>

int kbd_init(void);
void kbd_close(int fd);
int kbd_read_char(int fd, char *key_out);

#endif /* KBD_H */
