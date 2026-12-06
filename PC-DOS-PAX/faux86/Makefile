# Makefile — PAX PC XT emulator (Faux86-remake) pc.so
# Jadro C++ bez libstdc++ (-fno-exceptions -fno-rtti, new/delete v pc.cpp), linkovano gcc.
# -DARDUINO = genericka cesta jadra (bez Circle SDK), zaroven 16bit RGB565 framebuffer.
# Vystup: pc.so (sdilena knihovna, vstup _init), nahrava se do slotu PMI80.so.

CROSS    = arm-linux-gnueabi-
CC       = $(CROSS)gcc
CXX      = $(CROSS)g++
FX       = Faux86-remake/src

DEFS     = -DARDUINO -DPAX -DNDEBUG -U_FORTIFY_SOURCE
INCS     = -I$(FX) -Icompat -I.. -I/usr/arm-linux-gnueabi/include/
# PAX S920: BCM5892 = ARM1136J-S (ARMv6), bez VFP -> soft-float, bez hw deleni
ARCH     = -march=armv6 -mtune=arm1136j-s -marm -mfloat-abi=soft
COMMON   = -O2 $(ARCH) -fPIC -fsigned-char -fno-stack-protector -fno-common -w $(DEFS) $(INCS)
CXXFLAGS = $(COMMON) -fno-exceptions -fno-rtti -fno-threadsafe-statics -include pax_prelude.h
CFLAGS   = $(COMMON) -std=gnu99

# jadro: bez ata/netcard/packet/console/Debugger (nepouzivane) a bez opl3 (pouzivame OPL2)
FX_SRC   = Adlib Audio Config CPU DisneySoundSource DMA DriveManager InputManager MemUtils \
           opl opl3 PCSpeaker PIC PIT Ports PPI Ram Renderer SerialMouse SoundBlaster \
           TaskManager Timing UART Video VM Debugger
FX_OBJ   = $(addprefix obj/,$(addsuffix .o,$(FX_SRC)))
OBJ      = obj/pc.o obj/glibc_compat.o $(FX_OBJ)

all: pc.so

pc.so: $(OBJ)
	$(CC) -shared -fPIC -nostartfiles -o $@ $(OBJ) -lm
	@echo "Hotovo: $@ ($$(stat -c%s $@) bajtu)"
	@echo "GLIBC verze (musi byt <= 2.15):"; $(CROSS)objdump -T $@ | grep -o 'GLIBC_[0-9.]*' | sort -uV | tr '\n' ' '; echo

obj/pc.o: pc.cpp | obj
	$(CXX) $(CXXFLAGS) -c $< -o $@

obj/glibc_compat.o: glibc_compat.c | obj
	$(CC) $(CFLAGS) -c $< -o $@

obj/%.o: $(FX)/%.cpp | obj
	$(CXX) $(CXXFLAGS) -c $< -o $@

obj:
	mkdir -p obj

clean:
	rm -rf obj pc.so

.PHONY: all clean
