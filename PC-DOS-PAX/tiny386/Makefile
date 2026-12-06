# Makefile — PAX PC 386 emulator (tiny386) pc386.so
# Jadro tiny386 (C99) s upravami pro PAX (LPT1, pc_audio_rate); vga.c BPP=16 bez zmenseni (640x480).
# Vystup: pc386.so (sdilena knihovna, vstup _init), nahrava se do slotu PMI80.so.

CROSS    = arm-linux-gnueabi-
CC       = $(CROSS)gcc
T3       = tiny386

# PAX S920: BCM5892 = ARM1136J-S (ARMv6), bez VFP -> soft-float, bez hw deleni
ARCH     = -march=armv6 -mtune=arm1136j-s -marm -mfloat-abi=soft
DEFS     = -DPAX -DBPP=16 -DUSE_FMOPL -DNDEBUG -U_FORTIFY_SOURCE
INCS     = -I$(T3) -I..
CFLAGS   = -O2 $(ARCH) -fPIC -std=gnu99 -fno-stack-protector -fno-common -w $(DEFS) $(INCS)

T3_SRC   = i386 pc vga vgafont ide i8042 i8254 i8257 i8259 misc pci pcspk adlib fmopl sb16 ne2000 ini fpu
OBJ      = obj/pc386.o obj/glibc_compat.o $(addprefix obj/,$(addsuffix .o,$(T3_SRC)))

all: pc386.so

pc386.so: $(OBJ)
	$(CC) -shared -fPIC -nostartfiles -o $@ $(OBJ) -lm
	@echo "Hotovo: $@ ($$(stat -c%s $@) bajtu)"
	@echo "GLIBC verze (musi byt <= 2.15):"; $(CROSS)objdump -T $@ | grep -o 'GLIBC_[0-9.]*' | sort -uV | tr '\n' ' '; echo

obj/%.o: %.c | obj
	$(CC) $(CFLAGS) -c $< -o $@

obj/%.o: $(T3)/%.c | obj
	$(CC) $(CFLAGS) -c $< -o $@

obj:
	mkdir -p obj

clean:
	rm -rf obj pc386.so

.PHONY: all clean
