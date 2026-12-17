# Makefile — PAX CS retro 8bit (csretro.so): Ondra SPO 186 + PMD 85, frontend cr_main.c (odvozeny od AI/sordm5).
#   make        = csretro.so pro PAX -> lib/so/csretro.so (hodiny: strana 2, klavesa 4)
#   make host   = cr_host pro test na PC (screenshot do PPM, viz konec cr_main.c)
#   make test   = cr_test (jen jadra bez frontendu)

CROSS  = arm-linux-gnueabi-
CC     = $(CROSS)gcc
ARCH   = -marm -march=armv6 -mtune=arm1136j-s -mfloat-abi=soft
CFLAGS = $(ARCH) -O2 -fPIC -fsigned-char -fno-strict-aliasing -fno-stack-protector -U_FORTIFY_SOURCE -std=gnu99 -Wall -Wno-unused-function -Wno-format-truncation -I$(ZD)
ZD     = ../unrealspeccy/3rdparty/zlib
ZSRC   = $(ZD)/adler32.c $(ZD)/crc32.c $(ZD)/inffast.c $(ZD)/inflate.c $(ZD)/inftrees.c $(ZD)/uncompr.c $(ZD)/zutil.c
CORE   = m_ondra.c m_pmd85.c m_mato.c m_iq151.c m_tns.c m_hc08.c hc08_roms.c m_sapi.c sapi_roms.c sapi_net.c cr_zm.c cr_zlib.c i8080.c cr_psg.c cr_roms.c z80emu.c $(ZSRC)
HDRS   = machine.h i8080.h z80user.h z80config.h
SRC    = cr_main.c $(CORE) cr_compat.c ../glibc_compat.c

all: csretro.so

csretro.so: $(SRC) $(HDRS)
	$(CC) $(CFLAGS) -shared -nostartfiles -o $@ $(SRC) -static-libgcc -lm
	@echo "Hotovo: $@ ($$(stat -c%s $@) bajtu)"
	@echo "GLIBC verze (musi byt <= 2.15):"; $(CROSS)objdump -T $@ | grep -o 'GLIBC_[0-9.]*' | sort -uV | tr '\n' ' '; echo
	@if $(CROSS)nm -D $@ | grep -qE ' U (f|l)?stat$$'; then echo "CHYBA: importuje stat/fstat/lstat"; mv $@ $@.CHYBA; exit 1; fi

host: cr_host
cr_host: cr_main.c $(CORE) $(HDRS)
	gcc -O2 -w -DZX_HOST -std=gnu99 -I$(ZD) -o $@ cr_main.c $(CORE)

test: cr_test
cr_test: cr_test.c $(CORE) $(HDRS)
	gcc -O2 -w -std=gnu99 -I$(ZD) -o $@ cr_test.c $(CORE)

.PHONY: all host test
