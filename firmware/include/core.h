// #######################################################################
// ###                                                                 ###
// ###                   Core (Time Base, Constants)                   ###
// ###                                                                 ###
// #######################################################################
#ifndef CORE_H
#define CORE_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Character Codes ===
#define CORE_CHR_BS             0x08		// BS (Backspace)
#define CORE_CHR_LF             0x0A		// LF (LineFeed)
#define CORE_CHR_FF             0x0C		// FF (FormFeed, clear screen)
#define CORE_CHR_CR             0x0D		// CR (CarriageReturn)
#define CORE_CHR_ESC            0x1B		// ESC (Escape)
#define CORE_CHR_DEL            0x7F		// DEL (Delete, erases like BS)

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Inits Module: Timer 1 as 1 ms tick (CTC, prescaler 8, 2500 counts).
 *
 * The tick needs interrupts; the caller enables them with sei().
 */
void core_init();

/**
 * Gets the milliseconds since core_init(). Wraps after ~49 days.
 *
 * @return Milliseconds.
 */
uint32_t core_millis();

/**
 * Waits busy for the given time. Needs interrupts enabled.
 *
 * @param ms (I) Milliseconds to wait.
 */
void core_delay_ms(uint16_t ms);

#endif
