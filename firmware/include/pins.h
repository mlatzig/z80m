// #######################################################################
// ###                                                                 ###
// ###                   Pin Definitions (ATmega328P)                  ###
// ###                                                                 ###
// #######################################################################
// The board as the schematic z80-5.sch shows it, no rework.
#ifndef PINS_H
#define PINS_H 1

#include <avr/io.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Port B ===
#define PINB_WAIT           (1<<0)			// PB0: WAIT reset (low pulse clears the WAIT flip-flop)
#define PINB_CS_SD          (1<<1)			// PB1: CS of the JP4 module (SD card or NOR flash)
#define PINB_CS_PORT        (1<<2)			// PB2: CS of both MCP23S17 (also the SPI SS pin)
#define PINB_MOSI           (1<<3)			// PB3: MOSI
#define PINB_MISO           (1<<4)			// PB4: MISO
#define PINB_SCK            (1<<5)			// PB5: SCK

// === Port C ===
#define PINC_DX             0x0F			// PC0-PC3: D0-D3
#define PINC_RD             (1<<4)			// PC4: /RD
#define PINC_WR             (1<<5)			// PC5: /WR

// === Port D ===
#define PIND_RXD            (1<<0)			// PD0: RXD (console, JP3)
#define PIND_TXD            (1<<1)			// PD1: TXD (console, JP3)
#define PIND_IOREQ          (1<<2)			// PD2: /IOREQ
#define PIND_MREQ           (1<<3)			// PD3: /MREQ
#define PIND_DX             0xF0			// PD4-PD7: D4-D7

// === Chip selects of the shared SPI bus ===
// Each macro releases the others first and asserts its own last, so two
// selects are never low together, not even for one cycle.
#define CS_NONE()           do { PORTB|=(PINB_CS_PORT|PINB_CS_SD); } while (0)
#define CS_PORT()           do { PORTB|=(PINB_CS_SD); PORTB&=~(PINB_CS_PORT); } while (0)
#define CS_SD()             do { PORTB|=(PINB_CS_PORT); PORTB&=~(PINB_CS_SD); } while (0)

#endif
