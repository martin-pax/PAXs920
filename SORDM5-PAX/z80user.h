/* z80user.h - napojeni z80emu na SORD M5 (sord_core.c) */
#ifndef __Z80USER_INCLUDED__
#define __Z80USER_INCLUDED__

extern unsigned char sord_mem[65536];
extern int sord_ram_start;                 /* zapis jen od teto adresy (ROM + cartridge pod ni) */
int  sord_io_in(int port);
void sord_io_out(int port, int value);

#define Z80_READ_BYTE(address, x)   { (x) = sord_mem[(address) & 0xffff]; }
#define Z80_FETCH_BYTE(address, x)  Z80_READ_BYTE((address), (x))
#define Z80_READ_WORD(address, x)   { (x) = sord_mem[(address) & 0xffff] | (sord_mem[((address) + 1) & 0xffff] << 8); }
#define Z80_FETCH_WORD(address, x)  Z80_READ_WORD((address), (x))
#define Z80_WRITE_BYTE(address, x)  { int a_ = (address) & 0xffff; if (a_ >= sord_ram_start) sord_mem[a_] = (unsigned char)(x); }
#define Z80_WRITE_WORD(address, x)  { Z80_WRITE_BYTE((address), (x) & 0xff); Z80_WRITE_BYTE((address) + 1, ((x) >> 8) & 0xff); }
#define Z80_READ_WORD_INTERRUPT(address, x)   Z80_READ_WORD((address), (x))
#define Z80_WRITE_WORD_INTERRUPT(address, x)  Z80_WRITE_WORD((address), (x))
#define Z80_INPUT_BYTE(port, x)     { (x) = sord_io_in((port) & 0xff); }
#define Z80_INPUT_BYTE_A(port, x)   { (x) = sord_io_in((port) & 0xff); }
#define Z80_OUTPUT_BYTE(port, x)    { sord_io_out((port) & 0xff, (x)); }

#endif
