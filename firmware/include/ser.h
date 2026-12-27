// #######################################################################
// ###                                                                 ###
// ###            Soft Serial on JP5 (CP/M UR1: and UP1:)              ###
// ###                                                                 ###
// #######################################################################
// 9600 baud 8N1, bit-banged through the second port expander: JP5.2 = GPB0
// sends, JP5.3 = GPB1 receives. Every bit edge and sample point is a
// target on Timer1's count (2.5 MHz, wrapping every millisecond, unwrapped
// here), kept in 1/16 counts so the error does not add up over the ten
// bits; the pin access (about 13 us) only has to stay below a bit time.
//
// Receiving needs the caller to look: ser_poll() from the bus loop, once
// per round (also between back-to-back requests). It returns at once on an
// idle line; on a start bit it takes the character into a ring (about 1 ms)
// and returns, so the Z80 empties the ring meanwhile. The start edge is the
// middle between the last moment the line was known high - a look that saw
// high, or for a burst the end of the previous stop bit - and the first look
// that sees low. After a framing error or a glitch the line must be seen
// high first (a line held low costs one pin read per round). Characters
// that start while the firmware is busy elsewhere are lost or wrong.
// Sending blocks for one character (about 1.04 ms); nothing is received
// meanwhile.
//
// Pin, output and time come through hooks, so the module runs on the host
// against a simulated line.
#ifndef SER_H
#define SER_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Line ===
#define SER_BAUD                9600		// fixed

// === Time base: Timer1 of core.cpp (F_CPU/8, CTC wrapping every ms) ===
#ifdef F_CPU
#define SER_COUNTS_PER_MS       ((uint16_t)(F_CPU/8UL/1000UL))
#else
#define SER_COUNTS_PER_MS       2500		// host build: the board's 20 MHz
#endif

// === Ring ===
#define SER_RING_SIZE           128			// received bytes kept (a whole XMODEM packet)
static_assert((SER_RING_SIZE<=128)&&((SER_RING_SIZE&(SER_RING_SIZE-1))==0),"8-bit ring indices with a mask");

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Hook: level of the receive pin.
 *
 * @return 1 = high (idle, stop bit, a 1 bit), 0 = low.
 */
typedef uint8_t (*ser_rx_t)();

/**
 * Hook: sets the send pin.
 *
 * @param level (I) 1 = high, 0 = low.
 */
typedef void (*ser_tx_t)(uint8_t level);

/**
 * Hook: Timer1 count.
 *
 * @return 0 .. SER_COUNTS_PER_MS-1, counting up, wrapping every ms.
 */
typedef uint16_t (*ser_now_t)();

/**
 * Hook: milliseconds (core_millis), to tell an old look from a recent one.
 *
 * @return Milliseconds.
 */
typedef uint32_t (*ser_ms_t)();

/**
 * Sets the hooks and the state; on: the send pin idles high.
 *
 * @param on (I) 1 = soft serial in use (setup), 0 = off: nothing happens.
 * @param rx (I) Receive pin.
 * @param tx (I) Send pin.
 * @param now (I) Timer1 count.
 * @param ms (I) Milliseconds.
 */
void ser_init(uint8_t on, ser_rx_t rx, ser_tx_t tx, ser_now_t now, ser_ms_t ms);

/**
 * Tells whether the soft serial is on.
 *
 * @return 1 if on.
 */
uint8_t ser_on();

/**
 * Looks at the receive pin; on a start bit takes the character into the ring.
 */
void ser_poll();

/**
 * Tells whether a received byte waits.
 *
 * @return 1 if one waits.
 */
uint8_t ser_ready();

/**
 * Takes a received byte.
 *
 * @return The byte, 0 if none waits.
 */
uint8_t ser_getc();

/**
 * Sends one byte (blocks for about 1.04 ms; nothing when off).
 *
 * @param b (I) Byte.
 */
void ser_putc(uint8_t b);

/**
 * Gives the number of characters lost to a full ring.
 *
 * @return Overruns since ser_init().
 */
uint16_t ser_overruns();

#endif
