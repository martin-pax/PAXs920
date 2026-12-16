# Makefile — PAX SORD M5 (sordm5.so), jadro sord_core.c + z80emu, frontend sord.c (odvozeny od AI/zx).
#   make        = sordm5.so pro PAX  -> lib/so/sordm5.so (hodiny: strana 4, klavesa 9)
#   make host   = sord_host pro test na PC (screenshot do PPM, viz konec sord.c)

CROSS  = arm-linux-gnueabi-
CC     = $(CROSS)gcc
ARCH   = -marm -march=armv6 -mtune=arm1136j-s -mfloat-abi=soft
CFLAGS = $(ARCH) -O2 -fPIC -fsigned-char -fno-strict-aliasing -fno-stack-protector -U_FORTIFY_SOURCE -std=gnu99 -Wall -Wno-unused-function
SRC    = sord.c sord_core.c sord_rom.c sord_cart_ondra.c z80emu.c sord_compat.c ../glibc_compat.c

all: sordm5.so

sordm5.so: $(SRC) sord_core.h z80user.h z80config.h
	$(CC) $(CFLAGS) -shared -nostartfiles -o $@ $(SRC) -static-libgcc -lm
	@echo "Hotovo: $@ ($$(stat -c%s $@) bajtu)"
	@echo "GLIBC verze (musi byt <= 2.15):"; $(CROSS)objdump -T $@ | grep -o 'GLIBC_[0-9.]*' | sort -uV | tr '\n' ' '; echo
	@if $(CROSS)nm -D $@ | grep -qE ' U (f|l)?stat$$'; then echo "CHYBA: importuje stat/fstat/lstat"; mv $@ $@.CHYBA; exit 1; fi

host: sord_host
sord_host: sord.c sord_core.c sord_rom.c sord_cart_ondra.c z80emu.c sord_core.h
	gcc -O2 -w -DZX_HOST -std=gnu99 -o $@ sord.c sord_core.c sord_rom.c sord_cart_ondra.c z80emu.c

.PHONY: all host
