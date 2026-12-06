# Makefile — PAX ZX Spectrum 48/128 (jadro unrealspeccyp) zx.so
# Jadro ../unrealspeccy beze zmen, bez UI/SDL; ROMky zabudovane (USE_EXTERN_RESOURCES).
# Vystup: zx.so (sdilena knihovna, vstup _init) -> slot lib/zxemu.so (viz runupload.sh).
#   make        = zx.so pro PAX
#   make host   = zx_host pro test na PC (screenshot do PPM, viz konec zx.c)

CROSS    = arm-linux-gnueabi-
CC       = $(CROSS)gcc
CXX      = $(CROSS)g++
US       = ../unrealspeccy

# PAX S920: ARM1136J-S (ARMv6), soft-float
ARCH     = -marm -march=armv6 -mtune=arm1136j-s -mfloat-abi=soft
DEFS     = -D_LINUX -D_POSIX -DUSE_LIBRARY -DUSE_ZIP -DUSE_EXTERN_RESOURCES -DNDEBUG -U_FORTIFY_SOURCE
INCS     = -I$(US)/3rdparty/zlib -I$(US)/3rdparty/minizip -I$(US)/3rdparty/tinyxml2
CFLAGS   = $(ARCH) -O2 -fPIC -fsigned-char -fno-strict-aliasing -fno-stack-protector -w $(DEFS) $(INCS)
CXXFLAGS = $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++11

# jadro: vse krome platforem/UI (tinyxml2 jen kvuli #include v options.cpp)
CORE_DIRS = . z80 tools snapshot devices devices/fdd devices/input devices/sound
CORE_CXX  = $(foreach d,$(CORE_DIRS),$(wildcard $(US)/$(d)/*.cpp)) $(US)/platform/io.cpp \
            $(US)/platform/platform.cpp $(US)/platform/linux/io_select_linux.cpp \
            $(US)/3rdparty/tinyxml2/tinyxml2.cpp
CORE_C    = $(wildcard $(US)/3rdparty/zlib/*.c) $(wildcard $(US)/3rdparty/minizip/*.c)

OBJ  = obj/zx.o obj/zx_glue.o obj/zx_compat.o obj/glibc_compat.o obj/zx_roms.o \
       $(patsubst $(US)/%.cpp,obj/us/%.o,$(CORE_CXX)) $(patsubst $(US)/%.c,obj/us/%.o,$(CORE_C))

all: zx.so

# libstdc++ staticky (jen new/delete + par runtime funkci), ven jen libc
zx.so: $(OBJ)
	$(CC) -shared -fPIC -nostartfiles -o $@ $(OBJ) -static-libgcc -Wl,-Bstatic -lstdc++ -lsupc++ -Wl,-Bdynamic -lm
	@echo "Hotovo: $@ ($$(stat -c%s $@) bajtu)"
	@echo "GLIBC verze (musi byt <= 2.15):"; $(CROSS)objdump -T $@ | grep -o 'GLIBC_[0-9.]*' | sort -uV | tr '\n' ' '; echo

obj/zx.o: zx.c | obj
	$(CC) $(CFLAGS) -std=gnu99 -c $< -o $@
obj/zx_glue.o: zx_glue.cpp | obj
	$(CXX) $(CXXFLAGS) -c $< -o $@
obj/zx_compat.o: zx_compat.c | obj
	$(CC) $(CFLAGS) -std=gnu99 -c $< -o $@
obj/glibc_compat.o: ../glibc_compat.c | obj
	$(CC) $(CFLAGS) -std=gnu99 -c $< -o $@
obj/zx_roms.o: zx_roms.c | obj
	$(CC) $(CFLAGS) -c $< -o $@
obj/us/%.o: $(US)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
obj/us/%.o: $(US)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# ROMky jadra jako C pole (jmena podle devices/memory.cpp)
ROMS = sos128_0 sos128_1 sos48 service dos513f
zx_roms.c: $(addprefix $(US)/res/rom/,$(addsuffix .rom,$(ROMS)))
	@echo "// generovano Makefile z $(US)/res/rom" > $@
	@for r in $(ROMS); do (cd $(US)/res/rom && xxd -i $$r.rom) | sed "s/^unsigned char $${r}_rom\[\]/unsigned char $$r[]/; /_rom_len/d" >> $@; done

obj:
	mkdir -p obj

# ---- test na PC ----
HOBJ = $(patsubst obj/%,hobj/%,$(filter-out obj/zx.o obj/zx_compat.o obj/glibc_compat.o,$(OBJ)))
HFLAGS = -O2 -w $(DEFS) $(INCS)
host: zx_host
zx_host: hobj/zx_host.o $(HOBJ)
	g++ -o $@ $^
hobj/zx_host.o: zx.c
	@mkdir -p hobj
	gcc $(HFLAGS) -DZX_HOST -std=gnu99 -c $< -o $@
hobj/zx_glue.o: zx_glue.cpp
	@mkdir -p hobj
	g++ $(HFLAGS) -fno-rtti -fno-exceptions -c $< -o $@
hobj/zx_roms.o: zx_roms.c
	@mkdir -p hobj
	gcc $(HFLAGS) -c $< -o $@
hobj/us/%.o: $(US)/%.cpp
	@mkdir -p $(dir $@)
	g++ $(HFLAGS) -fno-rtti -fno-exceptions -c $< -o $@
hobj/us/%.o: $(US)/%.c
	@mkdir -p $(dir $@)
	gcc $(HFLAGS) -c $< -o $@

clean:
	rm -rf obj hobj zx.so zx_host zx_roms.c

.PHONY: all host clean
