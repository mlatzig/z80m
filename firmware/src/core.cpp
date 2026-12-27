// #######################################################################
// ###                                                                 ###
// ###                   Core (Time Base, Constants)                   ###
// ###                                                                 ###
// #######################################################################
#include "core.h"

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/wdt.h>
#include <util/atomic.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// 20 MHz / 8 = 2.5 MHz; 2500 counts are exactly 1 ms, so the tick does not
// drift.
#define CORE_T1_PRESCALE       (1<<CS11)
#define CORE_T1_TOP            ((uint16_t)(F_CPU/8UL/1000UL-1UL))

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static volatile uint32_t g_core_millis;		// Milliseconds since core_init()

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Disarms the Watchdog, before anything else runs.
 *
 * After a watchdog reset the watchdog stays armed with the shortest period;
 * the C runtime would not survive the .bss clearing. So this sits in .init3.
 */
static void _core_wdt_off() __attribute__((naked,used,section(".init3")));

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Inits Module.
void core_init() {
    TCCR1A=0;
    TCCR1B=(1<<WGM12)|CORE_T1_PRESCALE;
    TCNT1=0;
    OCR1A=CORE_T1_TOP;
    TIMSK1=(1<<OCIE1A);
    g_core_millis=0;
}

// Gets the milliseconds since core_init().
uint32_t core_millis() {
    uint32_t ms;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        ms=g_core_millis;
    }
    return ms;
}

// Waits busy for the given time.
void core_delay_ms(uint16_t ms) {
    uint32_t start=core_millis();
    while ((core_millis()-start)<ms) {
    }
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Disarms the Watchdog.
static void _core_wdt_off() {
    MCUSR=0;
    wdt_disable();
}

/************************************************************************/
/* ISR                                                                  */
/************************************************************************/

// 1 ms tick.
ISR(TIMER1_COMPA_vect) {
    g_core_millis++;
}
