# Makefile — PAX TI-59 / TI-58C / TI-58 (ti59.so): jadro Calc-U-59 (tinue/Calc-U, GPL-3.0) + frontend ti59.c
#   make        = ti59.so pro PAX -> lib/so/ti59.so (hodiny: strana 2, klavesa 8)
#   make host   = ti_host: test na PC (screenshot do PPM, viz konec ti59.c)
#   make roms   = ti_roms.c z upstream/ti59-rom (tinue/TI-59-ROM)
# upstream/calc-u = git clone https://github.com/tinue/Calc-U (sparse: products/calc-u-59/core)

CROSS = arm-linux-gnueabi-
ARCH  = -marm -march=armv6 -mtune=arm1136j-s -mfloat-abi=soft
CORE  = upstream/calc-u/products/calc-u-59/core
CSRC  = $(CORE)/TMC0501.cpp $(CORE)/TI59Machine.cpp $(CORE)/ROM.cpp $(CORE)/RAM.cpp $(CORE)/SolidStateRomModule.cpp ti59_glue.cpp
CXXF  = -O2 -fPIC -std=gnu++20 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-stack-protector -U_FORTIFY_SOURCE -w -I$(CORE)
CF    = -O2 -fPIC -std=gnu99 -Wall -Wno-unused-function -fno-stack-protector -U_FORTIFY_SOURCE

all: ti59.so

ti59.so: ti59.c ti_roms.c ti_compat.c ti59_glue.cpp $(CSRC) ../glibc_compat.c
	mkdir -p obj
	for f in $(CSRC); do $(CROSS)g++ $(ARCH) $(CXXF) -c $$f -o obj/$$(basename $$f .cpp).o || exit 1; done
	$(CROSS)gcc $(ARCH) $(CF) -c ti59.c -o obj/ti59.o
	$(CROSS)gcc $(ARCH) $(CF) -c ti_roms.c -o obj/ti_roms.o
	$(CROSS)gcc $(ARCH) $(CF) -c ti_compat.c -o obj/ti_compat.o
	$(CROSS)gcc $(ARCH) $(CF) -w -c ../glibc_compat.c -o obj/glibc_compat.o
	$(CROSS)gcc -shared -fPIC -nostartfiles -o $@ obj/*.o -static-libgcc -Wl,-Bstatic -lstdc++ -lsupc++ -Wl,-Bdynamic -lm
	@echo "Hotovo: $@ ($$(stat -c%s $@) bajtu)"
	@echo "GLIBC verze (musi byt <= 2.15):"; $(CROSS)objdump -T $@ | grep -o 'GLIBC_[0-9.]*' | sort -uV | tr '\n' ' '; echo
	@if $(CROSS)nm -D $@ | grep -qE ' U (f|l)?stat(64)?$$'; then echo "CHYBA: importuje stat/fstat/lstat"; mv $@ $@.CHYBA; exit 1; fi

host: ti_host
ti_host: ti59.c ti_roms.c ti59_glue.cpp $(CSRC)
	gcc -O2 -w -DTI_HOST -c ti59.c -o /tmp/ti_host_main.o
	gcc -O2 -c ti_roms.c -o /tmp/ti_host_roms.o
	g++ -O2 -std=gnu++20 -fno-exceptions -w -I$(CORE) -o $@ /tmp/ti_host_main.o /tmp/ti_host_roms.o $(CSRC)

roms:
	python3 -I tools/gen_ti_roms.py upstream/ti59-rom > ti_roms.c

.PHONY: all host roms
