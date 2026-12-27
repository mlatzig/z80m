// #######################################################################
// ###                                                                 ###
// ###                Host Unit Tests - Soft Serial on JP5             ###
// ###                                                                 ###
// #######################################################################
// Runs firmware/src/ser.cpp against a simulated line: the time runs in
// Timer1 counts (2.5 MHz) and advances on every hook call by what the
// board pays for it (a pin read over SPI about 13 us), the receive level is
// a function of that time. Exit code = number of failed checks.
#include "ser.h"
#include "testlib.h"

#include <stdio.h>
#include <math.h>
#include <vector>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Simulated costs (Timer1 counts, 0.4 us each) ===
#define TEST_COST_NOW           3			// reading TCNT1
#define TEST_COST_RX            32			// a pin read over SPI (13 us)
#define TEST_COST_TX            25			// a pin write over SPI (10 us)
#define TEST_COST_REQUEST       40			// an I/O request served between two polls (16 us)
#define TEST_JITTER_MAX         90			// jittery rounds: with the read 14..50 us between two looks

// === Simulated Timer1 ===
#define TEST_COUNTS_PER_MS      2500		// counts per ms (F_CPU/8 at 20 MHz)

// === Line ===
#define TEST_BIT                (2500000.0/9600.0)	// counts per bit
#define TEST_TX_TOLERANCE       8.0			// counts (3.2 us) an edge may be off
#define TEST_GAP                100.0		// counts between scripted characters
#define TEST_BITS               10			// start, 8 data, stop
#define TEST_HIGH               1
#define TEST_LOW                0
#define TEST_DATA_BITS          8			// 8N1
#define TEST_GLITCH             0.3			// a glitch lasts this part of a bit
#define TEST_T0                 12345.0		// start time of every test
#define TEST_ROUND_LONG         37			// slow bus rounds: with the read and a request 45 us (the board worst)
#define TEST_STUCK_POLLS        1000		// polls on a line held low
#define TEST_STUCK_COST         100.0		// counts a poll may cost on it (40 us)
#define TEST_STALE              2600.0		// counts from the last high look to a start (1.04 ms)

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
// one scripted character on the receive line
struct test_char_t {
    double start;							// time of the start edge
    double bit;								// bit length
    int value;								// 0..255
    int stop_low;							// 1 = framing error
    int glitch;								// 1 = only a short low pulse
    int stuck;								// 1 = low for the whole character time
};
static std::vector<test_char_t> g_test_line;	// what the PC sends
static double g_test_t;						// simulated time in counts
static std::vector<double> g_test_tx_t;		// send pin changes: time
static std::vector<int> g_test_tx_level;	// and level
static int g_test_jitter;					// 1 = random gaps between the looks
static unsigned g_test_seed;				// LCG state for the gaps
static double g_test_round_extra;			// added after every poll (a slow round)

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Receive pin hook: the scripted level now.
 *
 * @return Level.
 */
static uint8_t _test_rx();

/**
 * Send pin hook: logs the change.
 *
 * @param level (I) Level.
 */
static void _test_tx(uint8_t level);

/**
 * Timer1 hook.
 *
 * @return Count 0..2499.
 */
static uint16_t _test_now();

/**
 * Millisecond hook.
 *
 * @return Simulated milliseconds.
 */
static uint32_t _test_ms();

/**
 * Fresh line and log, soft serial on or off.
 *
 * @param on (I) 1 = on.
 */
static void _test_reset(uint8_t on);

/**
 * Scripts characters back to back after a gap, polls until they are over.
 *
 * @param values (I) Bytes.
 * @param n (I) How many.
 * @param factor (I) Bit length factor (1.0 = nominal).
 * @param stop_low (I) 1 = framing error on each.
 * @param glitch (I) 1 = short low pulses instead.
 */
static void _test_send(const int* values, int n, double factor, int stop_low, int glitch);

/**
 * Decodes the logged send pin at the bit middles from the first low edge.
 *
 * @param from (I) First log entry of the character.
 * @param value (O) Decoded byte.
 * @return 1 if start low and stop high.
 */
static int _test_decode_tx(size_t from, int* value);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Entry point.
int main() {
    // send: every value decodes at the bit middles, edges on the bit grid
    _test_reset(1);
    test_check(g_test_tx_level.size()==1&&g_test_tx_level[0]==TEST_HIGH,"init on: send pin idles high");
    int all_ok=1;
    for (int v=0;v<256;v++) {
        size_t from=g_test_tx_t.size();
        ser_putc((uint8_t)v);
        int got=-1;
        all_ok&=_test_decode_tx(from,&got)&&(got==v);
    }
    test_check(all_ok,"send: all 256 values decode");
    _test_reset(1);
    size_t from=g_test_tx_t.size();
    ser_putc(0x55);
    double t0=g_test_tx_t[from];
    int grid_ok=1;
    for (size_t i=from;i<g_test_tx_t.size();i++) {
        double k=(g_test_tx_t[i]-t0)/TEST_BIT;
        grid_ok&=(fabs(g_test_tx_t[i]-t0-floor(k+0.5)*TEST_BIT)<=TEST_TX_TOLERANCE);
    }
    test_check(grid_ok,"send 0x55: every edge on the 260.42-count grid");
    test_check(g_test_t-t0>=TEST_BITS*TEST_BIT-TEST_TX_TOLERANCE,"send: returns after the stop bit");

    // receive: all values at nominal and +-3 % bit time, back to back
    int vals[256];
    for (int v=0;v<256;v++) {
        vals[v]=v;
    }
    const double factors[3]={1.0,1.03,0.97};
    const double jfactors[3]={1.0,1.02,0.98};	// with gaps up to 50 us the stop bit allows +-2 %
    const char* names[3]={"receive: 256 values back to back, nominal","receive: 256 values, bit +3 %","receive: 256 values, bit -3 %"};
    for (int f=0;f<3;f++) {
        _test_reset(1);
        int ok=1;
        for (int part=0;part<2;part++) {	// two halves: the ring holds SER_RING_SIZE
            _test_send(&vals[part*SER_RING_SIZE],SER_RING_SIZE,factors[f],0,0);
            for (int v=part*SER_RING_SIZE;v<(part+1)*SER_RING_SIZE;v++) {
                ok&=ser_ready()&&(ser_getc()==v);
            }
        }
        test_check(ok&&!ser_ready()&&ser_overruns()==0,names[f]);
    }

    // the same with jittery gaps between the looks (the board's ms work,
    // interrupts and requests of different length)
    const char* jnames[3]={"jittery gaps 0-50 us: nominal","jittery gaps 0-50 us: bit +2 %","jittery gaps 0-50 us: bit -2 %"};
    for (int f=0;f<3;f++) {
        _test_reset(1);
        g_test_jitter=1;
        int ok=1;
        for (int part=0;part<2;part++) {
            _test_send(&vals[part*SER_RING_SIZE],SER_RING_SIZE,jfactors[f],0,0);
            for (int v=part*SER_RING_SIZE;v<(part+1)*SER_RING_SIZE;v++) {
                ok&=ser_ready()&&(ser_getc()==v);
            }
        }
        g_test_jitter=0;
        test_check(ok&&!ser_ready(),jnames[f]);
    }

    // glitch and framing error are dropped
    _test_reset(1);
    int one[1]={0x41};
    _test_send(one,1,1.0,0,1);
    test_check(!ser_ready(),"a glitch shorter than half a bit is no character");
    _test_send(one,1,1.0,1,0);
    test_check(!ser_ready(),"a low stop bit drops the character");
    _test_send(one,1,1.0,0,0);
    test_check(ser_ready()&&ser_getc()==0x41,"next character after them fine");

    // ring full: the 129th is an overrun
    _test_reset(1);
    int many[SER_RING_SIZE+1];
    for (int i=0;i<=SER_RING_SIZE;i++) {
        many[i]=i;
    }
    _test_send(many,SER_RING_SIZE+1,1.0,0,0);
    test_check(ser_overruns()==1,"129 bytes into the ring: one overrun");
    int order=1;
    for (int i=0;i<SER_RING_SIZE;i++) {
        order&=(ser_getc()==i);
    }
    test_check(order&&!ser_ready()&&ser_getc()==0,"ring keeps the first 128 in order, then empty gives 0");

    // slow bus rounds (the per-ms work on top of a request): the edge after a
    // stop bit is bounded by the end of the stop bit, not by an old look
    for (int f=1;f<3;f++) {
        _test_reset(1);
        g_test_round_extra=TEST_ROUND_LONG;
        _test_send(vals,SER_RING_SIZE,jfactors[f],0,0);
        int ok=1;
        for (int v=0;v<SER_RING_SIZE;v++) {
            ok&=ser_ready()&&(ser_getc()==v);
        }
        test_check(ok,f==1?"slow rounds (45 us): burst at bit +2 %":"slow rounds (45 us): burst at bit -2 %");
    }

    // a line held low: dropped, and each further poll costs one look
    _test_reset(1);
    g_test_line.clear();
    test_char_t st={g_test_t+TEST_GAP,TEST_BIT*1000,0,0,0,1};
    g_test_line.push_back(st);
    ser_poll();								// idle look first
    g_test_t+=2*TEST_GAP;
    ser_poll();								// takes the first "character", framing error
    double t1=g_test_t;
    for (int i=0;i<TEST_STUCK_POLLS;i++) {
        ser_poll();
    }
    test_check(!ser_ready()&&(g_test_t-t1)/TEST_STUCK_POLLS<TEST_STUCK_COST,"a line held low costs one look per poll, nothing received");

    // an old high look (more than 1 ms ago) gives no edge: typical gap
    _test_reset(1);
    g_test_line.clear();
    ser_poll();								// high look at t
    test_char_t ch={g_test_t+TEST_STALE,TEST_BIT,0x5A,0,0,0};
    g_test_line.push_back(ch);
    g_test_t=ch.start+TEST_COST_REQUEST;	// the next look comes just after the edge
    while (g_test_t<ch.start+TEST_BITS*TEST_BIT+TEST_GAP) {
        ser_poll();
        g_test_t+=TEST_COST_REQUEST;
    }
    test_check(ser_ready()&&ser_getc()==0x5A,"a high look 1.04 ms old: the edge from a typical gap, byte right");

    // off: nothing sent, nothing received
    _test_reset(0);
    test_check(!ser_on()&&g_test_tx_level.empty(),"off: send pin not touched at init");
    ser_putc(0x00);
    test_check(g_test_tx_level.empty(),"off: putc sends nothing");
    _test_send(one,1,1.0,0,0);
    test_check(!ser_ready(),"off: poll receives nothing");
    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Receive pin hook: the scripted level now.
static uint8_t _test_rx() {
    double t=g_test_t+TEST_COST_RX/2.0;		// sampled in the middle of the SPI read
    g_test_t+=TEST_COST_RX;
    for (size_t i=0;i<g_test_line.size();i++) {
        const test_char_t& c=g_test_line[i];
        if (c.glitch) {
            if ((t>=c.start)&&(t<c.start+TEST_GLITCH*c.bit)) {
                return TEST_LOW;
            }
            continue;
        }
        if ((t<c.start)||(t>=c.start+TEST_BITS*c.bit)) {
            continue;
        }
        if (c.stuck) {
            return TEST_LOW;
        }
        int k=(int)((t-c.start)/c.bit);
        if (k==0) {
            return TEST_LOW;
        }
        if (k==TEST_BITS-1) {
            return c.stop_low?TEST_LOW:TEST_HIGH;
        }
        return (uint8_t)((c.value>>(k-1))&1);
    }
    return TEST_HIGH;
}

// Send pin hook: logs the change.
static void _test_tx(uint8_t level) {
    g_test_tx_t.push_back(g_test_t);
    g_test_tx_level.push_back(level);
    g_test_t+=TEST_COST_TX;
}

// Timer1 hook.
static uint16_t _test_now() {
    g_test_t+=TEST_COST_NOW;
    return (uint16_t)((long long)g_test_t%TEST_COUNTS_PER_MS);
}

// Millisecond hook.
static uint32_t _test_ms() {
    return (uint32_t)(g_test_t/TEST_COUNTS_PER_MS);
}

// Fresh line and log, soft serial on or off.
static void _test_reset(uint8_t on) {
    g_test_line.clear();
    g_test_tx_t.clear();
    g_test_tx_level.clear();
    g_test_t=TEST_T0;
    g_test_round_extra=0;
    g_test_jitter=0;
    g_test_seed=1;
    ser_init(on,_test_rx,_test_tx,_test_now,_test_ms);
}

// Scripts characters back to back after a gap, polls until they are over.
static void _test_send(const int* values, int n, double factor, int stop_low, int glitch) {
    g_test_line.clear();
    double t=g_test_t+TEST_GAP;
    double bit=TEST_BIT*factor;
    for (int i=0;i<n;i++) {
        test_char_t c={t,bit,values[i],stop_low,glitch,0};
        g_test_line.push_back(c);
        t+=TEST_BITS*bit;
    }
    while (g_test_t<t+TEST_GAP) {
        ser_poll();
        if (g_test_jitter) {
            g_test_seed=g_test_seed*1103515245u+12345u;
            g_test_t+=(double)((g_test_seed>>16)%(TEST_JITTER_MAX+1));
        } else {
            g_test_t+=TEST_COST_REQUEST;	// a request served between two polls
        }
        g_test_t+=g_test_round_extra;
    }
}

// Decodes the logged send pin at the bit middles from the first low edge.
static int _test_decode_tx(size_t from, int* value) {
    if ((from>=g_test_tx_t.size())||(g_test_tx_level[from]!=TEST_LOW)) {
        return 0;
    }
    double t0=g_test_tx_t[from];
    int bits[TEST_BITS];
    for (int k=0;k<TEST_BITS;k++) {
        double t=t0+(k+0.5)*TEST_BIT;
        int level=TEST_HIGH;
        for (size_t i=from;i<g_test_tx_t.size()&&g_test_tx_t[i]<=t;i++) {
            level=g_test_tx_level[i];
        }
        bits[k]=level;
    }
    int v=0;
    for (int k=1;k<=TEST_DATA_BITS;k++) {
        v|=bits[k]<<(k-1);
    }
    *value=v;
    return (bits[0]==TEST_LOW)&&(bits[TEST_BITS-1]==TEST_HIGH);
}
