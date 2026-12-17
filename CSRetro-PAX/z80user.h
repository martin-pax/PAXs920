/* z80user.h - napojeni z80emu na stroje CS retro (Ondra m_ondra.c, TNS m_tns.c).
 * Sbernici nastavuje aktivni stroj (zm). Port ma 16 bitu: horni bajt B, u IN A,(n) a OUT (n),A registr A.
 * zm_stop: kdyz stroj potrebuje zastavit na hranici instrukce (preruseni TNS), nastavi ho na 1. */
#ifndef __Z80USER_INCLUDED__
#define __Z80USER_INCLUDED__

typedef struct {
    int  (*rd)(int addr);
    void (*wr)(int addr, int v);
    int  (*fetch)(int addr);                 /* cteni operacniho kodu (M1) */
    int  (*in)(int port);
    void (*out)(int port, int v, int elapsed);   /* elapsed = takty od zacatku Z80Emulate */
    int  (*rd_int)(int addr);                /* vektor IM2 (NULL = obycejne cteni slova) */
    int  (*rdop)(int addr);                  /* cteni operandu instrukce (NULL = jako rd); TNS HC-08 PFD */
} ZmBus;
extern ZmBus zm;
extern volatile int zm_stop;

#define Z80_READ_BYTE(address, x)   { (x) = zm.rd((address) & 0xffff); }
#define Z80_FETCH_BYTE(address, x)  { (x) = zm.rdop ? zm.rdop((address) & 0xffff) : zm.rd((address) & 0xffff); }
#define Z80_FETCH_OPCODE(address, x) { (x) = zm.fetch((address) & 0xffff); if (zm_stop) number_cycles = 0; }
#define Z80_READ_WORD(address, x)   { (x) = zm.rd((address) & 0xffff); (x) |= zm.rd(((address) + 1) & 0xffff) << 8; }
#define Z80_FETCH_WORD(address, x)  { int _lo, _hi; Z80_FETCH_BYTE((address), _lo); Z80_FETCH_BYTE((address) + 1, _hi); (x) = _lo | (_hi << 8); }
#define Z80_WRITE_BYTE(address, x)  { zm.wr((address) & 0xffff, (x) & 0xff); }
#define Z80_WRITE_WORD(address, x)  { Z80_WRITE_BYTE((address), (x) & 0xff); Z80_WRITE_BYTE((address) + 1, ((x) >> 8) & 0xff); }
#define Z80_READ_WORD_INTERRUPT(address, x)  { if (zm.rd_int) (x) = zm.rd_int((address) & 0xffff); else Z80_READ_WORD((address), (x)); }
#define Z80_WRITE_WORD_INTERRUPT(address, x) Z80_WRITE_WORD((address), (x))
#define Z80_INPUT_BYTE(port, x)     { (x) = zm.in(((port) & 0xff) | ((B) << 8)); }
#define Z80_INPUT_BYTE_A(port, x)   { (x) = zm.in(((port) & 0xff) | ((A) << 8)); }
#define Z80_OUTPUT_BYTE(port, x)    { zm.out(((port) & 0xff) | ((B) << 8), (x), elapsed_cycles); }
#define Z80_OUTPUT_BYTE_A(port, x)  { zm.out(((port) & 0xff) | ((A) << 8), (x), elapsed_cycles); }

#endif
