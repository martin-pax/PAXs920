CC = arm-none-linux-gnueabi-gcc
CFLAGS = -Os -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter -nostartfiles -shared

SRCS = \
  cpu/core.c \
  cpu/operations.c \
  device/graphic.c \
  device/rom.c \
  device/system.c \
  linux_main.c

OBJS = $(SRCS:.c=.o)

all: gw_fb
gw_fb: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

clean:
	rm -f $(OBJS) gw_fb
