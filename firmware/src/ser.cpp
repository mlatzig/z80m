// #######################################################################
// ###                                                                 ###
// ###            Soft Serial on JP5 (CP/M UR1: and UP1:)              ###
// ###                                                                 ###
// #######################################################################
#include "ser.h"

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Timing (1/16 Timer1 counts) ===
#define SER_FRAC                16			// fraction of a count
#define SER_BIT                 ((uint32_t)(((uint32_t)SER_COUNTS_PER_MS*1000UL*SER_FRAC+SER_BAUD/2)/SER_BAUD))	// 4167 = 260.42 counts
#define SER_HALF                (SER_BIT/2)	// to the middle of a bit

// === Frame (8N1) ===
#define SER_DATA_BITS           8			// data bits, LSB first
#define SER_STOP_BIT            (SER_DATA_BITS+1)	// bit index of the stop bit (start = 0)

// === Start edge (Timer1 counts) ===
// the edge lies between the last look that saw the line high and the
// first that sees it low; its estimate is the middle of the two. A gap
// longer than SER_GAP_MAX (the firmware was busy elsewhere) says nothing:
// then SER_GAP_TYPICAL is taken (one request of 16 us and one read of 13 us)
#define SER_GAP_MAX             250			// 100 us
#define SER_GAP_TYPICAL         75			// 30 us

// === Burst ===
// after a character the next start edge cannot come before the stop bit
// sample: that moment (plus 1/20 bit) is taken as the last time the line
// was known high. An exact sender's edge comes 0.5 bit later, a 3 % fast
// one's about 0.2 bit later minus the error of the edge estimate; the
// host test passes from 0 to 0.10 bit, 0.15 already loses the 3 % case
#define SER_STOP_REST           ((uint16_t)(SER_BIT/20/SER_FRAC))	// 13 counts

// === Ring ===
#define SER_RING_MASK           (SER_RING_SIZE-1)	// SER_RING_SIZE is a power of 2

// === Levels ===
#define SER_HIGH                1			// idle, stop bit, a 1 bit
#define SER_LOW                 0			// start bit, a 0 bit

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_ser_on;					// 1 = in use
static ser_rx_t g_ser_rx;					// receive pin
static ser_tx_t g_ser_tx;					// send pin
static ser_now_t g_ser_now;					// Timer1 count
static ser_ms_t g_ser_ms;					// milliseconds
static uint16_t g_ser_prev;					// last Timer1 count read
static uint32_t g_ser_clock;				// unwrapped time in 1/16 counts
static uint8_t g_ser_ring[SER_RING_SIZE];	// received bytes
static uint8_t g_ser_head;					// next free slot
static uint8_t g_ser_tail;					// next byte to take
static uint16_t g_ser_overruns;				// bytes lost to a full ring
static uint16_t g_ser_last_high;			// Timer1 count before the last read that saw high
static uint32_t g_ser_last_high_ms;			// and the millisecond of it
static uint8_t g_ser_need_high;				// 1 = after an error: wait for an idle line

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Reads the time: Timer1 unwrapped (reads less than 1 ms apart inside a character).
 *
 * @return Time in 1/16 counts.
 */
static uint32_t _ser_time();

/**
 * Waits until the time passes a target.
 *
 * @param target (I) Time in 1/16 counts.
 */
static void _ser_wait(uint32_t target);

/**
 * Takes one character whose start edge is known.
 *
 * @param edge (I) Estimated start edge, time in 1/16 counts.
 * @return 1 = stored (or lost to a full ring), 0 = glitch or framing error.
 */
static uint8_t _ser_char(uint32_t edge);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Sets the hooks and the state; on: the send pin idles high.
void ser_init(uint8_t on, ser_rx_t rx, ser_tx_t tx, ser_now_t now, ser_ms_t ms) {
    g_ser_on=on;
    g_ser_rx=rx;
    g_ser_tx=tx;
    g_ser_now=now;
    g_ser_ms=ms;
    g_ser_prev=0;
    g_ser_clock=0;
    g_ser_head=0;
    g_ser_tail=0;
    g_ser_overruns=0;
    g_ser_last_high=0;
    g_ser_last_high_ms=0;
    g_ser_need_high=1;						// no character before an idle line
    if (on) {
        g_ser_tx(SER_HIGH);
    }
}

// Tells whether the soft serial is on.
uint8_t ser_on() {
    return g_ser_on;
}

// Looks at the receive pin; on a start bit takes the character into the ring.
void ser_poll() {
    if (!g_ser_on) {
        return;
    }
    uint16_t p=g_ser_now();					// just before the read: both reads sample
    uint8_t level=g_ser_rx();				// at the same point after their start
    uint32_t ms=g_ser_ms();
    if (level==SER_HIGH) {
        g_ser_last_high=p;
        g_ser_last_high_ms=ms;
        g_ser_need_high=0;
        return;
    }
    if (g_ser_need_high) {
        return;								// still the low after an error (or a line held low)
    }
    // the edge: the middle since the last high look, if that look is recent
    int32_t gap=(int32_t)(ms-g_ser_last_high_ms)*SER_COUNTS_PER_MS+(int32_t)p-(int32_t)g_ser_last_high;
    if ((gap<0)||(gap>SER_GAP_MAX)) {
        gap=SER_GAP_TYPICAL;
    }
    g_ser_prev=p;							// the clock goes on from p
    uint32_t edge=g_ser_clock-(uint32_t)gap*SER_FRAC/2;
    if (!_ser_char(edge)) {
        g_ser_need_high=1;
        return;
    }
    // the next edge comes after the stop bit: its earliest time counts as
    // the last high look (a burst does not wait for the bus loop to see high)
    uint16_t t=g_ser_prev;					// the count before the stop bit read
    uint16_t e=(uint16_t)(t+SER_STOP_REST);
    g_ser_last_high_ms=g_ser_ms();
    if (e>=SER_COUNTS_PER_MS) {
        e=(uint16_t)(e-SER_COUNTS_PER_MS);
        g_ser_last_high_ms++;
    }
    g_ser_last_high=e;
}

// Tells whether a received byte waits.
uint8_t ser_ready() {
    return g_ser_head!=g_ser_tail;
}

// Takes a received byte.
uint8_t ser_getc() {
    if (g_ser_head==g_ser_tail) {
        return 0;
    }
    uint8_t b=g_ser_ring[g_ser_tail&SER_RING_MASK];
    g_ser_tail++;
    return b;
}

// Sends one byte (blocks for about 1.04 ms; nothing when off).
void ser_putc(uint8_t b) {
    if (!g_ser_on) {
        return;
    }
    g_ser_prev=g_ser_now();
    uint32_t base=_ser_time();
    g_ser_tx(SER_LOW);
    for (uint8_t i=0;i<SER_DATA_BITS;i++) {
        _ser_wait(base+(uint32_t)(i+1)*SER_BIT);
        g_ser_tx((b>>i)&1);
    }
    _ser_wait(base+(uint32_t)SER_STOP_BIT*SER_BIT);
    g_ser_tx(SER_HIGH);
    _ser_wait(base+(uint32_t)(SER_STOP_BIT+1)*SER_BIT);
}

// Gives the number of characters lost to a full ring.
uint16_t ser_overruns() {
    return g_ser_overruns;
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Reads the time: Timer1 unwrapped.
static uint32_t _ser_time() {
    uint16_t n=g_ser_now();
    uint16_t d=(n>=g_ser_prev)?(uint16_t)(n-g_ser_prev):(uint16_t)(n+SER_COUNTS_PER_MS-g_ser_prev);
    g_ser_prev=n;
    g_ser_clock+=(uint32_t)d*SER_FRAC;
    return g_ser_clock;
}

// Waits until the time passes a target.
static void _ser_wait(uint32_t target) {
    while ((int32_t)(_ser_time()-target)<0) {
    }
}

// Takes one character whose start edge is known.
static uint8_t _ser_char(uint32_t edge) {
    _ser_wait(edge+SER_HALF);
    if (g_ser_rx()==SER_HIGH) {
        return 0;							// shorter than half a bit: a glitch
    }
    uint8_t b=0;
    for (uint8_t i=0;i<SER_DATA_BITS;i++) {
        _ser_wait(edge+SER_HALF+(uint32_t)(i+1)*SER_BIT);
        if (g_ser_rx()==SER_HIGH) {
            b|=(uint8_t)(1<<i);
        }
    }
    _ser_wait(edge+SER_HALF+(uint32_t)SER_STOP_BIT*SER_BIT);
    if (g_ser_rx()!=SER_HIGH) {
        return 0;							// framing error: dropped
    }
    if ((uint8_t)(g_ser_head-g_ser_tail)>=SER_RING_SIZE) {
        g_ser_overruns++;
        return 1;
    }
    g_ser_ring[g_ser_head&SER_RING_MASK]=b;
    g_ser_head++;
    return 1;
}
