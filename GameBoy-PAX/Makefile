# Makefile — PAX GBA (gpSP) frontend gba.so
# gpSP libretro jadro + nas mini-frontend gba.c. ARM dynarec (armv6, soft-float).
# Vystup: gba.so (sdilena knihovna, vstup _init), nahrava se do slotu PMI80.so.

CROSS   = arm-linux-gnueabi-
CC      = $(CROSS)gcc
CXX     = $(CROSS)g++
GP      = gpsp
LRC     = $(GP)/libretro/libretro-common

ARCH    = -marm -march=armv6
DEFS    = -DHAVE_STRINGS_H -DHAVE_STDINT_H -DHAVE_INTTYPES_H -D__LIBRETRO__ -DINLINE=inline \
          -DHAVE_DYNAREC -DARM_ARCH -DMMAP_JIT_CACHE -DFRONTEND_SUPPORTS_RGB565 -DNDEBUG
INCS    = -I../AI -I$(GP)/libretro -I$(LRC)/include -I$(GP)
CFLAGS  = $(ARCH) -O3 -fPIC -fsigned-char -fno-strict-aliasing -Wno-unused-result $(DEFS) $(INCS)
CXXFLAGS= $(CFLAGS) -fno-rtti -fno-exceptions -std=c++11
ASFLAGS = $(ARCH) -fPIC $(DEFS) $(INCS)

CORE_C = main.c gba_memory.c savestate.c input.c sound.c cheats.c memmap.c serial.c \
         gbp.c rfu.c serial_proto.c libretro/libretro.c gba_cc_lut.c cpu_threaded.c
LRC_C  = compat/compat_posix_string.c compat/compat_strl.c compat/fopen_utf8.c \
         encodings/encoding_utf.c file/file_path.c file/file_path_io.c \
         streams/file_stream.c string/stdstring.c time/rtime.c vfs/vfs_implementation.c

# GB/GBC jadro Gambatte (libretro). Vlastni kopie libretro-common i retro_* symboly
# by kolidovaly s gpSP -> vse slinkujeme do jednoho gambatte_all.o (ld -r),
# retro_* prejmenujeme na gb_retro_* a vse ostatni zlokalizujeme.
GB      = gambatte
GBSRC   = $(GB)/libgambatte/src
GBLR    = $(GB)/libgambatte/libretro
GBLRC   = $(GB)/libgambatte/libretro-common
GB_CXX  = bootloader cpu gambatte initstate interrupter interruptrequester gambatte-memory \
          sound statesaver tima video video_libretro mem/cartridge mem/cartridge_libretro \
          mem/huc3 mem/memptrs mem/rtc sound/channel1 sound/channel2 sound/channel3 \
          sound/channel4 sound/duty_unit sound/envelope_unit sound/length_counter \
          video/ly_counter video/lyc_irq video/next_m0_time video/ppu video/sprite_mapper
GB_LRC  = compat/compat_posix_string compat/compat_snprintf compat/compat_strcasestr \
          compat/compat_strl compat/fopen_utf8 encodings/encoding_utf file/file_path \
          file/file_path_io streams/file_stream streams/file_stream_transforms \
          string/stdstring time/rtime vfs/vfs_implementation
GB_OBJ  = $(addprefix gbobj/src/,$(addsuffix .o,$(GB_CXX))) gbobj/lr/libretro.o \
          gbobj/lr/gambatte_log.o gbobj/lr/blipper.o gbobj/lr/cc_resampler.o \
          $(addprefix gbobj/lrc/,$(addsuffix .o,$(GB_LRC)))
GB_INC  = -I$(GBSRC) -I$(GB)/libgambatte/include -I$(GB)/common -I$(GB)/common/resample \
          -I$(GBLR) -I$(GBLRC)/include
GB_DEFS = -D__LIBRETRO__ -DHAVE_STDINT_H -DHAVE_INTTYPES_H -DCC_RESAMPLER_NO_HIGHPASS \
          -DVIDEO_RGB565 -DNDEBUG
GB_FLAGS= $(ARCH) -O2 -fPIC -fsigned-char -w $(GB_DEFS) $(GB_INC)

# GB/GBC jadro gnuboy (rofl0r/gnuboy) + nas sys/ adapter gnuboy_pax.c (gnub_retro_*).
# Stejny trik jako Gambatte: ld -r do gnuboy_all.o, ven jen gnub_retro_* (cpu, hw, rom, fb... lokalni).
GNB     = gnuboy
GNB_C   = lcd refresh lcdc palette cpu mem rtc hw sound events keytable menu loader save debug emu \
          rccmds rckeys rcvars rcfile exports split path inflate miniz_tinfl \
          xz/xz_crc32 xz/xz_crc64 xz/xz_dec_lzma2 xz/xz_dec_stream xz/xz_dec_bcj sys/nix/nix
GNB_OBJ = $(addprefix gnbobj/,$(addsuffix .o,$(GNB_C))) gnbobj/gnuboy_pax.o
GNB_FLAGS = $(ARCH) -O3 -fPIC -fsigned-char -w -DGNUBOY_PAX -DIS_LITTLE_ENDIAN -DHAVE_USLEEP \
          -DVERSION='"pax"' -DNDEBUG -I$(GNB) -I$(GNB)/sys/nix -I$(LRC)/include

OBJ = gba.o glibc_compat.o gba_compat.o gambatte_all.o gnuboy_all.o \
      $(addprefix $(GP)/,$(CORE_C:.c=.o)) \
      $(addprefix $(LRC)/,$(LRC_C:.c=.o)) \
      $(GP)/video.o $(GP)/cpu.o $(GP)/bios_data.o $(GP)/arm/arm_stub.o

all: gba.so

# libstdc++ nepotrebujeme (-fno-rtti -fno-exceptions), linkujeme gcc -> jen libc/libm
gba.so: $(OBJ)
	$(CC) -shared -fPIC -nostartfiles -o $@ $(OBJ) -static-libgcc -Wl,-Bstatic -lstdc++ -lsupc++ -Wl,-Bdynamic -lm
	@echo "Hotovo: $@ ($$(stat -c%s $@) bajtu)"
	@$(CROSS)objdump -T $@ | grep -E 'GLIBC_2\.(1[6-9]|2[0-9]|3[0-9])' && echo "!!! POZOR: nove glibc symboly" || true

glibc_compat.o: ../AI/glibc_compat.c
	$(CC) $(CFLAGS) -std=gnu99 -c $< -o $@

gbobj/src/%.o: $(GBSRC)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(GB_FLAGS) -fno-exceptions -fno-rtti -std=c++98 -c $< -o $@
gbobj/lr/%.o: $(GBLR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(GB_FLAGS) -fno-exceptions -fno-rtti -std=c++98 -c $< -o $@
gbobj/lr/%.o: $(GBLR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(GB_FLAGS) -std=gnu99 -c $< -o $@
gbobj/lrc/%.o: $(GBLRC)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(GB_FLAGS) -std=gnu99 -c $< -o $@

gambatte_all.o: $(GB_OBJ)
	$(CROSS)ld -r -o gambatte_raw.o $(GB_OBJ)
	$(CROSS)nm -g --defined-only gambatte_raw.o | awk '$$3 ~ /^retro_/ {print $$3" gb_"$$3}' > gambatte_syms.txt
	$(CROSS)objcopy --redefine-syms=gambatte_syms.txt -w --keep-global-symbol='gb_retro_*' gambatte_raw.o $@

gnbobj/gnuboy_pax.o: gnuboy_pax.c
	@mkdir -p $(dir $@)
	$(CC) $(GNB_FLAGS) -std=gnu99 -c $< -o $@
gnbobj/%.o: $(GNB)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(GNB_FLAGS) -std=gnu99 -c $< -o $@

gnuboy_all.o: $(GNB_OBJ)
	$(CROSS)ld -r -o gnuboy_raw.o $(GNB_OBJ)
	$(CROSS)objcopy -w --keep-global-symbol='gnub_retro_*' gnuboy_raw.o $@

%.o: %.c
	$(CC) $(CFLAGS) -std=gnu99 -c $< -o $@
%.o: %.cc
	$(CXX) $(CXXFLAGS) -c $< -o $@
%.o: %.S
	$(CC) $(ASFLAGS) -c $< -o $@

clean:
	rm -rf $(OBJ) gba.so gbobj gnbobj gambatte_raw.o gambatte_syms.txt gnuboy_raw.o

.PHONY: all clean
