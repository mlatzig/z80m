// #######################################################################
// ###                                                                 ###
// ###                 SRAM Access (Z80 held in RESET)                 ###
// ###                                                                 ###
// #######################################################################
// In RESET the Z80 floats address and data bus, but its control outputs
// only "enter an inactive state" (Zilog UM0080): /MREQ, /RD and /WR may well
// be DRIVEN HIGH by the Z80, on the same nets as PD3/PC4/PC5 (z80-5.sch, no
// series resistors). Driving them high from here is no conflict; driving
// them low is. So they idle HIGH while the bus is taken, and /MREQ goes low
// only together with one /RD or /WR strobe, a few hundred nanoseconds per
// access - not for the whole session.
#include "mem.h"
#include "pins.h"
#include "port.h"

#include <avr/io.h>
#include <util/delay.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Timing ===
// four NOPs at 20 MHz = 200 ns: covers the access time of a 70 ns SRAM
#define MEM_STROBE_DELAY()      do { __asm__ __volatile__("nop\n\tnop\n\tnop\n\tnop"); } while (0)
#define MEM_RESET_SETTLE_US     10			// RESET held before the bus is taken (>> 3 clocks)

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Turns the data pins into outputs and puts a byte on them.
 *
 * @param b (I) Byte.
 */
static inline void _mem_data_out(uint8_t b);

/**
 * Turns the data pins into inputs (no pull-ups).
 */
static inline void _mem_data_in();

/**
 * Reads the data pins.
 *
 * @return Byte.
 */
static inline uint8_t _mem_data_get();

/**
 * One read strobe: /MREQ and /RD low, sample the data pins, both high.
 *
 * @return Byte read.
 */
static inline uint8_t _mem_strobe_read();

/**
 * One write strobe: /MREQ and /WR low, both high again.
 */
static inline void _mem_strobe_write();

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Takes or releases the SRAM bus.
void mem_enable(uint8_t on) {
    _mem_data_in();
    if (on) {
        port_z80_reset(1);
        _delay_us(MEM_RESET_SETTLE_US);		// a running cycle ends before we drive
        PORTB&=~(PINB_WAIT);				// WAIT flip-flop held cleared
        PORTC|=(PINC_RD|PINC_WR);			// inactive high before driving
        PORTD|=(PIND_MREQ);
        DDRC|=(PINC_RD|PINC_WR);
        DDRD|=(PIND_MREQ);
        port_addr_dir(1);
    } else {
        PORTC|=(PINC_RD|PINC_WR);			// still driven high while the
        PORTD|=(PIND_MREQ);					// address bus is let go
        port_addr_dir(0);
        DDRC&=~(PINC_RD|PINC_WR);
        DDRD&=~(PIND_MREQ);
        PORTC&=~(PINC_RD|PINC_WR);			// no pull-ups on released pins
        PORTD&=~(PIND_MREQ);
        PORTB|=(PINB_WAIT);					// WAIT reset idle high
    }
}

// Writes one byte.
void mem_set(uint16_t addr, uint8_t b) {
    _mem_data_out(b);
    port_addr_set(addr);
    _mem_strobe_write();
}

// Reads one byte.
uint8_t mem_get(uint16_t addr) {
    _mem_data_in();
    port_addr_set(addr);
    return _mem_strobe_read();
}

// Reads one byte and writes another to the same address.
uint8_t mem_xchg(uint16_t addr, uint8_t b) {
    uint8_t r=mem_get(addr);
    _mem_data_out(b);
    _mem_strobe_write();
    return r;
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Turns the data pins into outputs and puts a byte on them.
static inline void _mem_data_out(uint8_t b) {
    PORTC=(uint8_t)((PORTC&~PINC_DX)|(b&PINC_DX));
    PORTD=(uint8_t)((PORTD&~PIND_DX)|(b&PIND_DX));
    DDRC|=(PINC_DX);
    DDRD|=(PIND_DX);
}

// Turns the data pins into inputs.
static inline void _mem_data_in() {
    DDRC&=~(PINC_DX);
    DDRD&=~(PIND_DX);
    PORTC&=~(PINC_DX);
    PORTD&=~(PIND_DX);
}

// Reads the data pins.
static inline uint8_t _mem_data_get() {
    return (uint8_t)((PINC&PINC_DX)|(PIND&PIND_DX));
}

// One read strobe.
static inline uint8_t _mem_strobe_read() {
    PORTD&=~(PIND_MREQ);
    PORTC&=~(PINC_RD);
    MEM_STROBE_DELAY();
    uint8_t b=_mem_data_get();
    PORTC|=(PINC_RD);
    PORTD|=(PIND_MREQ);
    return b;
}

// One write strobe.
static inline void _mem_strobe_write() {
    PORTD&=~(PIND_MREQ);
    PORTC&=~(PINC_WR);
    MEM_STROBE_DELAY();
    PORTC|=(PINC_WR);
    PORTD|=(PIND_MREQ);
}
