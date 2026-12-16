/* z80config.h - konfigurace z80emu pro SORD M5 */
#ifndef __Z80CONFIG_INCLUDED__
#define __Z80CONFIG_INCLUDED__

/* HALT: emulace se zastavi (CPU pak "spi" do preruseni - resi sord_core.c),
 * RETI: zastavi se, aby CTC (daisy chain) ukoncilo obsluhu preruseni. */
#define Z80_CATCH_HALT
#define Z80_CATCH_RETI

#define Z80_STATUS_FLAG_HALT  Z80_STATUS_HALT
#define Z80_STATUS_FLAG_DI    Z80_STATUS_DI
#define Z80_STATUS_FLAG_EI    Z80_STATUS_EI
#define Z80_STATUS_FLAG_RETI  Z80_STATUS_RETI
#define Z80_STATUS_FLAG_RETN  Z80_STATUS_RETN

#endif
