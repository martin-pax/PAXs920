# Makefile — PAX Genesis (PicoDrive) frontend genesis.so
# C jadra (FAME 68k + CZ80), bez asm, bez 32X/SMS. Zvuk zkompilovan, vypnuty za behu.
# Vystup: genesis.so (sdilena knihovna, vstup _init), nahrava se do slotu PMI80.so.

CROSS   = arm-linux-gnueabi-
CC      = $(CROSS)gcc
# PicoDrive 2.05 vendorovany v mega-pi (master upstream ma NO_32X regrese).
PD      = mega-pi-ref/picodrive

# C cpu jadra, vyrez 32X a SMS. Zadne -D_ASM_* (chceme ciste C cesty).
DEFS    = -DNO_32X -DNO_SMS -DEMU_F68K -D_USE_CZ80 -DNDEBUG -DEL_LOGMASK=0
INCS    = -I$(PD) -I$(PD)/zlib -I/usr/arm-linux-gnueabi/include/
CFLAGS  = -O3 -fPIC -fsigned-char -std=gnu99 -fno-strict-aliasing \
          -fno-common -Wno-unused-result $(DEFS) $(INCS)

# --- zdroje jadra PicoDrive ---
PICO_OBJ = \
  $(PD)/pico/pico.o $(PD)/pico/cart.o $(PD)/pico/memory.o \
  $(PD)/pico/sek.o $(PD)/pico/z80if.o $(PD)/pico/videoport.o $(PD)/pico/draw2.o \
  $(PD)/pico/draw.o $(PD)/pico/mode4.o $(PD)/pico/misc.o $(PD)/pico/eeprom.o \
  $(PD)/pico/patch.o $(PD)/pico/debug.o $(PD)/pico/media.o \
  $(PD)/pico/carthw/carthw.o $(PD)/pico/carthw/eeprom_spi.o \
  $(PD)/pico/carthw/svp/svp.o $(PD)/pico/carthw/svp/memory.o $(PD)/pico/carthw/svp/ssp16.o \
  $(PD)/pico/sound/sound.o $(PD)/pico/sound/sn76496.o $(PD)/pico/sound/ym2612.o \
  $(PD)/pico/sound/ym2413.o $(PD)/pico/sound/resampler.o $(PD)/pico/sound/mix.o \
  $(PD)/pico/cd/mcd.o $(PD)/pico/cd/memory.o $(PD)/pico/cd/sek.o $(PD)/pico/cd/cdc.o \
  $(PD)/pico/cd/cdd.o $(PD)/pico/cd/cd_image.o $(PD)/pico/cd/cd_parse.o \
  $(PD)/pico/cd/gfx.o $(PD)/pico/cd/gfx_dma.o $(PD)/pico/cd/misc.o $(PD)/pico/cd/pcm.o \
  $(PD)/pico/cd/megasd.o \
  $(PD)/pico/pico/pico.o $(PD)/pico/pico/memory.o $(PD)/pico/pico/xpcm.o \
  $(PD)/cpu/fame/famec.o $(PD)/cpu/cz80/cz80.o

# zlib (bez example a bez _symb variant)
ZLIB_OBJ = \
  $(PD)/zlib/adler32.o $(PD)/zlib/compress.o $(PD)/zlib/crc32.o $(PD)/zlib/deflate.o \
  $(PD)/zlib/gzio.o $(PD)/zlib/inflate.o $(PD)/zlib/infback.o $(PD)/zlib/inftrees.o \
  $(PD)/zlib/inffast.o $(PD)/zlib/zutil.o $(PD)/zlib/trees.o $(PD)/zlib/uncompr.o

OBJ = genesis.o glibc_compat.o $(PICO_OBJ) $(ZLIB_OBJ)

all: genesis.so

genesis.so: $(OBJ)
	$(CC) -shared -fPIC -nostartfiles -o $@ $(OBJ) -lm
	@echo "Hotovo: $@ ($$(stat -c%s $@) bajtu)"

# famec.c (FAME 68000) = horky kod, optimalizovat (picodrive doporucuje -O2 -fno-expensive-optimizations)
$(PD)/cpu/fame/famec.o: $(PD)/cpu/fame/famec.c
	$(CC) -O2 -fno-expensive-optimizations -fPIC -fsigned-char -std=gnu99 -fno-strict-aliasing -fno-common $(DEFS) $(INCS) -c $< -o $@

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f genesis.o glibc_compat.o genesis.so $(PICO_OBJ) $(ZLIB_OBJ)

.PHONY: all clean
