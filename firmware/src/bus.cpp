// #######################################################################
// ###                                                                 ###
// ###            Z80 Bus: Loading, Start, I/O Request Loop            ###
// ###                                                                 ###
// #######################################################################
#include "bus.h"
#include "core.h"
#include "cpm_bin.h"
#include "cpm_sym.h"
#include "cpmpatch.h"
#include "disk.h"
#include "ioreq.h"
#include "mem.h"
#include "monitor_bin.h"
#include "pins.h"
#include "port.h"
#include "ser.h"
#include "uart.h"

#include <avr/interrupt.h>
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <avr/wdt.h>
#include <util/delay.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Z80 opcodes ===
#define BUS_OP_JP               0xC3		// JP nn

// === CP/M image: CBASE as assembled (cpmsym.sh checks bios.z80's copy), the patch points lie inside ===
static_assert(CPM_SYM_CBASE==BUS_CPM_START,"BUS_CPM_START is CBASE of cpm22.z80");
static_assert(BUS_CPM_BLOCK_COUNT*BUS_CPM_BLOCK_SIZE==BUS_BIOS_START-BUS_CPM_START,"CCP+BDOS is whole warm boot blocks");
static_assert(CPM_BIN_SIZE>BUS_BIOS_START-BUS_CPM_START,"CPM_BIN holds CCP+BDOS from BUS_CPM_START, then the BIOS");
static_assert(CPM_SYM_DIRWID1<BUS_BIOS_START-BUS_CPM_START&&CPM_SYM_DIRWID2<BUS_BIOS_START-BUS_CPM_START,"DIR widths in the warm boot part");
static_assert(CPM_SYM_CONIN_MASK<CPM_BIN_SIZE&&CPM_SYM_CONOUT_MASK<CPM_BIN_SIZE,"console masks inside CPM_BIN");

// === Timing ===
#define BUS_WAIT_PULSE_US       1			// PB0 low before the first start
#define BUS_IOREQ_END_LOOPS     255			// polls for /IOREQ high, ~4 cycles each

// === End of a request ===
// The low pulse on PB0 (PRE of IC5) ends the wait. /IOREQ drives CLR: if
// PB0 went high again while /IOREQ is still low, Q (= /WAIT) would latch
// low, the Z80 would finish this cycle and then wait for good in the next
// M1 - a silent hang. So PB0 is held low until /IOREQ reads high (bounded
// poll), whatever the Z80 clock.
// The data pins of an IN are released on a fixed time instead, because
// the next opcode fetch follows too soon for a poll: D0-D3 at 0.15 us and
// D4-D7 at 0.30 us after the cbi (8 MHz Z80, no NOP). The bus keeps its level for the short time
// until the Z80 samples it.
// MEASURED, not computed (2026-12-26, test-phase2, 115200): releasing
// at 0.35/0.40 us (6 NOPs, from a timing calculation)
// crashed the Z80 right after an IN in 3 of 11 runs - the controller still
// drove the bus while the next opcode came; 0.15/0.30 us ran 12 of 12
// runs clean. z80-5.sch draws an 8 MHz oscillator; a slower Z80 needs the
// data held longer (one more NOP for 6 MHz).
#define BUS_WAIT_BIT            0			// PB0, must match PINB_WAIT
#define BUS_IOREQ_BIT           2			// PD2, must match PIND_IOREQ
// two NOPs = 2 cycles after the cbi, and again between the two releases
#define BUS_HOLD_NOPS           "nop\n\tnop\n\t"

#if ((1<<BUS_WAIT_BIT)!=PINB_WAIT)
#error "BUS_WAIT_BIT does not match PINB_WAIT"
#endif
#if ((1<<BUS_IOREQ_BIT)!=PIND_IOREQ)
#error "BUS_IOREQ_BIT does not match PIND_IOREQ"
#endif
#if (F_CPU!=20000000UL)
#error "BUS_HOLD_NOPS assumes a 20 MHz controller"
#endif

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint32_t g_bus_requests;				// requests served since bus_run()

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Serves one I/O request; /IOREQ is low and the Z80 waits.
 */
static void _bus_serve();

/**
 * Reports the halted Z80 and restarts the board through the watchdog.
 *
 * @param start (I) core_millis() when the Z80 was released.
 */
static void _bus_halted(uint32_t start) __attribute__((noreturn));

/**
 * Reads the data pins.
 *
 * @return Byte.
 */
static inline uint8_t _bus_data_get();

/**
 * Puts a byte on the data pins (their direction is not touched).
 *
 * @param b (I) Byte.
 */
static inline void _bus_data_set(uint8_t b);

/**
 * Loads an image from flash into the SRAM and a JP at BUS_RESET_VECTOR; the Z80 must be in RESET.
 *
 * @param img (I) Image in PROGMEM.
 * @param size (I) Bytes.
 * @param addr (I) Load address.
 * @param start (I) Target of the JP at BUS_RESET_VECTOR.
 * @param patch (I) 1 = pass every byte through cpmpatch_apply() (CPM_BIN).
 */
static void _bus_load(const uint8_t* img, uint16_t size, uint16_t addr, uint16_t start, uint8_t patch);

/**
 * Copies one 128-byte block of CCP+BDOS from CPM_BIN (hook of the warm boot port).
 *
 * @param n (I) Block 0..BUS_CPM_BLOCK_COUNT-1.
 * @param dst (O) BUS_CPM_BLOCK_SIZE bytes.
 * @return 1 = copied, 0 = n out of range.
 */
static uint8_t _bus_cpm_block(uint8_t n, uint8_t* dst);

/**
 * Soft serial hook of ioreq: takes a received byte.
 *
 * @return The byte, -1 if none waits.
 */
static int16_t _bus_ser_getc();

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Loads the monitor to BUS_MONITOR_START and writes JP BUS_MONITOR_START to BUS_RESET_VECTOR.
void bus_load_monitor() {
    _bus_load(MONITOR_BIN,MONITOR_BIN_SIZE,BUS_MONITOR_START,BUS_MONITOR_START,0);
}

// Loads CP/M (CCP+BDOS+BIOS) to BUS_CPM_START and writes JP BUS_BIOS_START to BUS_RESET_VECTOR.
void bus_load_cpm() {
    _bus_load(CPM_BIN,CPM_BIN_SIZE,BUS_CPM_START,BUS_BIOS_START,1);
}

// Releases the Z80 and serves its I/O requests for good.
void bus_run() {
    ioreq_init(uart_read,uart_rx_ready,uart_putc,_bus_cpm_block,core_millis);
    uint8_t ser=ser_on();
    ioreq_ser(ser,_bus_ser_getc,ser_ready,ser_putc);
    g_bus_requests=0;

    DDRD&=~(PIND_IOREQ);					// /IOREQ: input, no pull-up
    PORTD&=~(PIND_IOREQ);
    PORTB&=~(PINB_WAIT);					// WAIT flip-flop cleared
    _delay_us(BUS_WAIT_PULSE_US);
    PORTB|=(PINB_WAIT);
    port_z80_reset(0);

    uint32_t start=core_millis();
    uint32_t last=start;
    for (;;) {
        if (!(PIND&PIND_IOREQ)) {
            _bus_serve();
        }
        // every round, so a start bit waits at most one request plus one
        // pin read (about 30 us)
        if (ser) {
            ser_poll();
        }
        uint32_t now=core_millis();
        if (now!=last) {
            last=now;
            disk_idle(now);
            if (port_z80_halt()) {
                _bus_halted(start);
            }
        }
    }
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Serves one I/O request; /IOREQ is low and the Z80 waits.
static void _bus_serve() {
    g_bus_requests++;
    uint8_t port=port_addr_get_lo();
    if (PINC&PINC_WR) {
        _bus_data_set(IOREQ_DEFAULT);		// IN: never a stale byte
        DDRC|=(PINC_DX);
        DDRD|=(PIND_DX);
        _bus_data_set(ioreq_in(port));
    } else {
        ioreq_out(port,_bus_data_get());
    }

    // data pins as inputs, computed ahead: the release below is timed
    uint8_t ddrc=(uint8_t)(DDRC&~PINC_DX);
    uint8_t ddrd=(uint8_t)(DDRD&~PIND_DX);
    uint8_t n=BUS_IOREQ_END_LOOPS;
    cli();
    __asm__ __volatile__(
        "cbi %[portb],%[wait]\n\t"			// end the wait
        BUS_HOLD_NOPS						// the Z80 samples an IN
        "out %[ddrc],%[vc]\n\t"				// release D0-D3 (0.15 us)
        BUS_HOLD_NOPS
        "out %[ddrd],%[vd]\n\t"				// release D4-D7 (0.30 us)
        "1: sbic %[pind],%[ioreq]\n\t"		// /IOREQ high:
        "rjmp 2f\n\t"						// done
        "dec %[n]\n\t"						// else poll again,
        "brne 1b\n\t"						// a bounded number of times
        "2: sbi %[portb],%[wait]\n\t"		// WAIT reset idle again
        : [n] "+r" (n)
        : [portb] "I" (_SFR_IO_ADDR(PORTB)), [wait] "I" (BUS_WAIT_BIT),
          [ddrc] "I" (_SFR_IO_ADDR(DDRC)), [vc] "r" (ddrc),
          [ddrd] "I" (_SFR_IO_ADDR(DDRD)), [vd] "r" (ddrd),
          [pind] "I" (_SFR_IO_ADDR(PIND)), [ioreq] "I" (BUS_IOREQ_BIT)
    );
    sei();
    PORTC&=~(PINC_DX);						// no pull-ups on the data bus
    PORTD&=~(PIND_DX);
}

// Reports the halted Z80 and restarts the board through the watchdog.
static void _bus_halted(uint32_t start) {
    uint32_t ms=core_millis()-start;
    port_z80_reset(1);
    if (disk_sync()!=DISK_OK) {
        uart_puts_P(PSTR("\r\nDisk buffer NOT written back (SD error)"));
    }
    uart_puts_P(PSTR("\r\nZ80 halted, "));
    uart_put_dec(g_bus_requests);
    uart_puts_P(PSTR(" requests in "));
    uart_put_dec(ms);
    uart_puts_P(PSTR(" ms\r\n"));
    wdt_enable(WDTO_15MS);
    for (;;) {
    }
}

// Reads the data pins.
static inline uint8_t _bus_data_get() {
    return (uint8_t)((PINC&PINC_DX)|(PIND&PIND_DX));
}

// Puts a byte on the data pins (their direction is not touched).
static inline void _bus_data_set(uint8_t b) {
    PORTC=(uint8_t)((PORTC&~PINC_DX)|(b&PINC_DX));
    PORTD=(uint8_t)((PORTD&~PIND_DX)|(b&PIND_DX));
}

// Loads an image from flash into the SRAM and a JP at BUS_RESET_VECTOR; the Z80 must be in RESET.
static void _bus_load(const uint8_t* img, uint16_t size, uint16_t addr, uint16_t start, uint8_t patch) {
    mem_enable(1);
    for (uint16_t i=0;i<size;i++) {
        uint8_t b=pgm_read_byte(&img[i]);
        if (patch) {
            b=cpmpatch_apply(i,b);
        }
        mem_set(addr++,b);
    }
    mem_set(BUS_RESET_VECTOR,BUS_OP_JP);
    mem_set(BUS_RESET_VECTOR+1,(uint8_t)(start&0xFF));
    mem_set(BUS_RESET_VECTOR+2,(uint8_t)(start>>8));
    mem_enable(0);
}

// Soft serial hook of ioreq: takes a received byte.
static int16_t _bus_ser_getc() {
    return ser_ready()?(int16_t)ser_getc():-1;
}

// Copies one 128-byte block of CCP+BDOS from CPM_BIN (hook of the warm boot port).
static uint8_t _bus_cpm_block(uint8_t n, uint8_t* dst) {
    if (n>=BUS_CPM_BLOCK_COUNT) {
        return 0;
    }
    uint16_t ofs=(uint16_t)n*BUS_CPM_BLOCK_SIZE;
    for (uint8_t i=0;i<BUS_CPM_BLOCK_SIZE;i++,ofs++) {
        dst[i]=cpmpatch_apply(ofs,pgm_read_byte(&CPM_BIN[ofs]));
    }
    return 1;
}
