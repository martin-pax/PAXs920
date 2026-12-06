# Makefile — PAX Commodore 64 emulator (jadro floooh/chips) c64.so
# Cely emulator je hlavickovy C (chips) -> jedna prekladova jednotka c64front.c.
# Vystup: c64.so (sdilena knihovna, vstup _init), nahrava se do slotu PMI80.so.

CROSS    = arm-linux-gnueabi-
CC       = $(CROSS)gcc

DEFS     = -DNDEBUG -U_FORTIFY_SOURCE -DM6581_NO_AUDIO
INCS     = -Ichips -Isystems -I..
# PAX S920: BCM5892 = ARM1136J-S (ARMv6), bez VFP -> soft-float, bez hw deleni
ARCH     = -march=armv6 -mtune=arm1136j-s -marm -mfloat-abi=soft
CFLAGS   = -O2 $(ARCH) -fPIC -fsigned-char -fno-stack-protector -fno-common \
           -fno-strict-aliasing -w -std=gnu11 $(DEFS) $(INCS)

all: c64.so

c64.so: c64front.c $(wildcard chips/*.h) $(wildcard systems/*.h) ../font8x8_basic.h
	$(CC) $(CFLAGS) -shared -nostartfiles -o $@ c64front.c -lm
	@echo "Hotovo: $@ ($$(stat -c%s $@) bajtu)"
	@echo "GLIBC verze (musi byt <= 2.15):"; $(CROSS)objdump -T $@ | grep -o 'GLIBC_[0-9.]*' | sort -uV | tr '\n' ' '; echo

clean:
	rm -f c64.so hosttest.png hosttest_full.png

.PHONY: all clean
