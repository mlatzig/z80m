// #######################################################################
// ###                                                                 ###
// ###                SRAM Access (Z80 held in RESET)                  ###
// ###                                                                 ###
// #######################################################################
// In RESET the Z80 floats its address and data bus and drives its control
// outputs inactive; the controller then drives /MREQ, /RD, /WR (ATmega pins)
// and the address bus (expander 0). Data goes over PC0-3 / PD4-7.
#ifndef MEM_H
#define MEM_H 1

#include <stdint.h>

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Takes or releases the SRAM bus.
 *
 * Taking puts the Z80 into RESET first. Releasing turns every bus pin of the
 * controller back into an input; the Z80 stays in RESET.
 *
 * @param on (I) 1 = take the bus, 0 = release it.
 */
void mem_enable(uint8_t on);

/**
 * Writes one byte (bus must be taken).
 *
 * @param addr (I) Address.
 * @param b (I) Byte.
 */
void mem_set(uint16_t addr, uint8_t b);

/**
 * Reads one byte (bus must be taken).
 *
 * @param addr (I) Address.
 * @return Byte.
 */
uint8_t mem_get(uint16_t addr);

/**
 * Reads one byte and writes another to the same address, with a single
 * address setup (bus must be taken).
 *
 * @param addr (I) Address.
 * @param b (I) Byte written after the read.
 * @return Byte read.
 */
uint8_t mem_xchg(uint16_t addr, uint8_t b);

#endif
