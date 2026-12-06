CC ?= arm-none-eabi-gcc  #gcc
CFLAGS ?= -shared -fPIC -I /usr/arm-linux-gnueabi/include/-O3 -fsigned-char -std=c99 -nostartfiles -static # -O2 -std=gnu11 -Wall -Wextra -Wno-unused-parameter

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
	$(CC) $(CFLAGS)  -o libosal.so   $(OBJS)

clean:
	rm -f $(OBJS) gw_fb
