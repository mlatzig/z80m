// #######################################################################
// ###                                                                 ###
// ###                  UART (Console, USART0 on JP3)                  ###
// ###                                                                 ###
// #######################################################################
#include "uart.h"
#include "config.h"
#include "pins.h"

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === RX ring ===
#define UART_RX_MASK           (UART_RX_SIZE-1)

#if (UART_RX_SIZE & UART_RX_MASK)
#error "UART_RX_SIZE must be a power of two"
#endif

// === Baud rate ===
// U2X: UBRR = F_CPU / (8 * baud) - 1, rounded
#define UART_UBRR(baud)        ((uint16_t)((F_CPU+4UL*(baud))/(8UL*(baud))-1UL))

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static volatile uint8_t g_uart_rx[UART_RX_SIZE];	// RX ring
static volatile uint8_t g_uart_rx_head;		// written by the ISR
static volatile uint8_t g_uart_rx_tail;		// written by uart_read()
static volatile uint8_t g_uart_rx_overrun;	// ring was full

/************************************************************************/
/* Data                                                                 */
/************************************************************************/
static const uint16_t UART_UBRR_TABLE[CONFIG_BAUD_COUNT] PROGMEM = {
    UART_UBRR(9600UL),
    UART_UBRR(115200UL)
};
static const char UART_NAME_9600[] PROGMEM = "9600";
static const char UART_NAME_115200[] PROGMEM = "115200";

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Inits USART0.
void uart_init(uint8_t rate) {
    if (rate>=CONFIG_BAUD_COUNT) {
        rate=CONFIG_BAUD_9600;
    }
    uint16_t ubrr=pgm_read_word(&UART_UBRR_TABLE[rate]);
    UCSR0B=0;
    UBRR0H=(uint8_t)(ubrr>>8);
    UBRR0L=(uint8_t)ubrr;
    UCSR0A=(1<<U2X0);
    UCSR0C=(1<<UCSZ01)|(1<<UCSZ00);
    g_uart_rx_head=0;
    g_uart_rx_tail=0;
    g_uart_rx_overrun=0;
    PORTD|=(PIND_RXD);						// RXD pull-up: idle high with JP3 open
    UCSR0B=(1<<RXCIE0)|(1<<RXEN0)|(1<<TXEN0);
}

// Takes one byte from the RX ring.
int16_t uart_read() {
    uint8_t tail=g_uart_rx_tail;
    if (tail==g_uart_rx_head) {
        return -1;
    }
    uint8_t c=g_uart_rx[tail];
    g_uart_rx_tail=(uint8_t)((tail+1)&UART_RX_MASK);
    return c;
}

// Tells whether a byte is waiting in the RX ring (does not take it).
uint8_t uart_rx_ready() {
    return (uint8_t)(g_uart_rx_tail!=g_uart_rx_head);
}

// Sends one byte.
void uart_putc(uint8_t c) {
    while (!(UCSR0A&(1<<UDRE0))) {
    }
    UDR0=c;
}

// Sends a string from flash.
void uart_puts_P(const char* s) {
    uint8_t c;
    while ((c=pgm_read_byte(s++))!=0) {
        uart_putc(c);
    }
}

// Sends an unsigned number in decimal.
void uart_put_dec(uint32_t v) {
    char digits[10];
    uint8_t n=0;
    do {
        digits[n++]=(char)('0'+v%10);
        v/=10;
    } while (v);
    while (n) {
        uart_putc((uint8_t)digits[--n]);
    }
}

// Sends a number in hex.
void uart_put_hex(uint16_t v, uint8_t digits) {
    while (digits--) {
        uint8_t d=(uint8_t)((v>>(digits*4))&0x0F);
        uart_putc((uint8_t)(d<10?'0'+d:'A'+d-10));
    }
}

// Gets the name of a baud index.
const char* uart_rate_name_P(uint8_t rate) {
    return (rate==CONFIG_BAUD_115200)?UART_NAME_115200:UART_NAME_9600;
}

// Tells whether bytes were dropped, and clears the flag.
uint8_t uart_overrun() {
    uint8_t o=g_uart_rx_overrun;
    g_uart_rx_overrun=0;
    return o;
}

/************************************************************************/
/* ISR                                                                  */
/************************************************************************/

// Byte received: into the ring, or dropped (overrun) if it is full.
ISR(USART_RX_vect) {
    uint8_t c=UDR0;
    uint8_t head=g_uart_rx_head;
    uint8_t next=(uint8_t)((head+1)&UART_RX_MASK);
    if (next==g_uart_rx_tail) {
        g_uart_rx_overrun=1;
        return;
    }
    g_uart_rx[head]=c;
    g_uart_rx_head=next;
}
