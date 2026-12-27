// #######################################################################
// ###                                                                 ###
// ###                  UART (Console, USART0 on JP3)                  ###
// ###                                                                 ###
// #######################################################################
// 8N1 with U2X at 20 MHz: 9600 = UBRR 259 (+0.16 %), 115200 = UBRR 21
// (-1.36 %). RX runs through an interrupt into a ring, TX is blocking.
//
// The rate is chosen once at boot from the config block and never changes
// while running.
#ifndef UART_H
#define UART_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
#define UART_RX_SIZE            64			// RX ring (power of two; holds 63)

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Inits USART0 (RX interrupt on, interrupts are enabled by the caller).
 *
 * @param rate (I) Baud index CONFIG_BAUD_*; out of range falls back to 9600.
 */
void uart_init(uint8_t rate);

/**
 * Takes one byte from the RX ring.
 *
 * @return The byte, or -1 if the ring is empty.
 */
int16_t uart_read();

/**
 * Tells whether a byte is waiting in the RX ring (does not take it).
 *
 * @return 1 if a byte is waiting.
 */
uint8_t uart_rx_ready();

/**
 * Sends one byte (waits for the transmit register).
 *
 * @param c (I) The byte.
 */
void uart_putc(uint8_t c);

/**
 * Sends a string from flash.
 *
 * @param s (I) Zero-terminated string in PROGMEM.
 */
void uart_puts_P(const char* s);

/**
 * Sends an unsigned number in decimal, without leading zeros.
 *
 * @param v (I) Number.
 */
void uart_put_dec(uint32_t v);

/**
 * Sends a number in upper-case hex with a fixed number of digits.
 *
 * @param v (I) Number.
 * @param digits (I) Digits, 1..4.
 */
void uart_put_hex(uint16_t v, uint8_t digits);

/**
 * Gets the name of a baud index ("9600", "115200").
 *
 * @param rate (I) Baud index CONFIG_BAUD_*.
 * @return Zero-terminated string in PROGMEM.
 */
const char* uart_rate_name_P(uint8_t rate);

/**
 * Tells whether bytes were dropped because the ring was full, and clears
 * the flag.
 *
 * @return 1 if bytes were lost since the last call.
 */
uint8_t uart_overrun();

#endif
