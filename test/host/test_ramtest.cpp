// #######################################################################
// ###                                                                 ###
// ###               Host Unit Tests - SRAM Test Logic                 ###
// ###                                                                 ###
// #######################################################################
// Runs firmware/src/ramtest.cpp against a simulated 64 KB SRAM with
// injected faults. Exit code = number of failed checks.
#include "ramtest.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Simulated SRAM ===
#define TEST_MEM_SIZE           65536UL		// simulated SRAM

// === Faults ===
#define TEST_FAULT_NONE         0
#define TEST_FAULT_D3_LOW       1			// data bit 3 stuck at 0
#define TEST_FAULT_D3_HIGH      2			// data bit 3 stuck at 1
#define TEST_FAULT_A15_LOW      3			// A15 stuck at 0: upper half mirrors lower
#define TEST_FAULT_A0_A8_AND    4			// A0 and A8 shorted (wired-AND)
#define TEST_FAULT_ADDR_LOW     5			// address line g_test_line stuck at 0
#define TEST_FAULT_ADDR_HIGH    6			// address line g_test_line stuck at 1
#define TEST_FAULT_ABSENT       7			// no SRAM: the bus keeps the last driven byte

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_test_mem[TEST_MEM_SIZE];	// the cells
static uint8_t g_test_fault;				// TEST_FAULT_*
static uint32_t g_test_xchg_calls;			// calls of the exchange function
static uint8_t g_test_line;					// address line of TEST_FAULT_ADDR_*
static uint8_t g_test_bus;					// last byte driven (TEST_FAULT_ABSENT)

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Runs all checks.
 *
 * @return Number of failed checks.
 */
int main();

/**
 * Maps a bus address to the cell it really reaches under the fault.
 *
 * @param addr (I) Address on the bus.
 * @return Cell index.
 */
static uint16_t _test_cell(uint16_t addr);

/**
 * Writes one byte like the faulty memory would store it.
 *
 * @param addr (I) Address on the bus.
 * @param b (I) Byte.
 */
static void _test_write(uint16_t addr, uint8_t b);

/**
 * Reads one byte like the faulty memory would return it, then writes.
 *
 * @param addr (I) Address on the bus.
 * @param b (I) Byte to write after the read.
 * @return Byte read.
 */
static uint8_t _test_xchg(uint16_t addr, uint8_t b);

/**
 * Runs one complete test with the given fault and step size.
 *
 * @param fault (I) TEST_FAULT_*.
 * @param step (I) Bytes per ramtest_step() call.
 * @param t (O) The finished test state.
 * @return Result of the last ramtest_step().
 */
static uint8_t _test_run(uint8_t fault, uint16_t step, ramtest_t* t);

/**
 * Tells whether every cell reachable under the fault is zero.
 *
 * @return 1 if all zero.
 */
static int _test_all_zero();

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Runs all checks.
int main() {
    ramtest_t t;
    char name[64];

    // the pattern changes with every single address bit
    int pattern_ok=1;
    for (uint8_t bit=0;bit<16;bit++) {
        if (ramtest_pattern(0x1234)==ramtest_pattern((uint16_t)(0x1234^(1u<<bit)))) {
            pattern_ok=0;
        }
    }
    test_check(pattern_ok,"pattern_sees_every_address_bit");
    test_check(ramtest_pattern(0x12AB)==(0x12^0xAB),"pattern_lo_xor_hi");

    const uint16_t steps[]={1,256,65535};
    for (unsigned s=0;s<sizeof(steps)/sizeof(steps[0]);s++) {
        uint16_t step=steps[s];

        // sound memory
        snprintf(name,sizeof(name),"sound_ok step %u",step);
        test_check(_test_run(TEST_FAULT_NONE,step,&t)==RAMTEST_OK,name);
        snprintf(name,sizeof(name),"sound_zeroed step %u",step);
        test_check(_test_all_zero(),name);
        snprintf(name,sizeof(name),"sound_xchg_all step %u",step);
        test_check(g_test_xchg_calls==TEST_MEM_SIZE,name);

        // stuck data bit: exact first error
        snprintf(name,sizeof(name),"d3_low_found step %u",step);
        test_check(_test_run(TEST_FAULT_D3_LOW,step,&t)==RAMTEST_ERROR,name);
        snprintf(name,sizeof(name),"d3_low_report step %u",step);
        test_check(t.err_addr==0x0008 && t.err_wrote==0x08 && t.err_read==0x00,name);

        // the other faults: found, report consistent, cleared to the end
        const uint8_t faults[]={TEST_FAULT_D3_LOW,TEST_FAULT_D3_HIGH,TEST_FAULT_A15_LOW,TEST_FAULT_A0_A8_AND};
        for (unsigned f=0;f<sizeof(faults);f++) {
            snprintf(name,sizeof(name),"fault %u found step %u",faults[f],step);
            test_check(_test_run(faults[f],step,&t)==RAMTEST_ERROR,name);
            snprintf(name,sizeof(name),"fault %u report step %u",faults[f],step);
            test_check(t.err_wrote==ramtest_pattern(t.err_addr) && t.err_read!=t.err_wrote,name);
            snprintf(name,sizeof(name),"fault %u xchg_all step %u",faults[f],step);
            test_check(g_test_xchg_calls==TEST_MEM_SIZE,name);
        }
    }

    // every address line stuck at 0 and at 1
    for (uint8_t line=0;line<16;line++) {
        g_test_line=line;
        for (uint8_t f=TEST_FAULT_ADDR_LOW;f<=TEST_FAULT_ADDR_HIGH;f++) {
            snprintf(name,sizeof(name),"A%u stuck %u found",line,f-TEST_FAULT_ADDR_LOW);
            test_check(_test_run(f,256,&t)==RAMTEST_ERROR,name);
            snprintf(name,sizeof(name),"A%u stuck %u report",line,f-TEST_FAULT_ADDR_LOW);
            test_check(t.err_wrote==ramtest_pattern(t.err_addr) && t.err_read!=t.err_wrote,name);
        }
    }

    // exact reports for A15: the first cell read back holds $80 from $8000
    g_test_line=15;
    _test_run(TEST_FAULT_ADDR_LOW,256,&t);
    test_check(t.err_addr==0x0000 && t.err_wrote==0x00 && t.err_read==0x80,"A15 stuck 0 exact");
    _test_run(TEST_FAULT_ADDR_HIGH,256,&t);
    test_check(t.err_addr==0x0000 && t.err_wrote==0x00 && t.err_read==0x80,"A15 stuck 1 exact");

    // no SRAM at all
    test_check(_test_run(TEST_FAULT_ABSENT,256,&t)==RAMTEST_ERROR,"absent found");
    test_check(g_test_xchg_calls==TEST_MEM_SIZE,"absent xchg_all");

    // once done, further steps change nothing
    _test_run(TEST_FAULT_NONE,256,&t);
    uint32_t calls=g_test_xchg_calls;
    test_check(ramtest_step(&t,256)==RAMTEST_OK && g_test_xchg_calls==calls,"done_stays_done");

    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Maps a bus address to the cell.
static uint16_t _test_cell(uint16_t addr) {
    switch (g_test_fault) {
    case TEST_FAULT_A15_LOW:
        return (uint16_t)(addr&0x7FFF);
    case TEST_FAULT_ADDR_LOW:
        return (uint16_t)(addr&~(1u<<g_test_line));
    case TEST_FAULT_ADDR_HIGH:
        return (uint16_t)(addr|(1u<<g_test_line));
    case TEST_FAULT_A0_A8_AND: {
        uint16_t both=(uint16_t)((addr&0x0001) && (addr&0x0100));
        return (uint16_t)((addr&~0x0101u)|(both?0x0101u:0u));
    }
    default:
        return addr;
    }
}

// Writes one byte.
static void _test_write(uint16_t addr, uint8_t b) {
    if (g_test_fault==TEST_FAULT_D3_LOW) {
        b&=(uint8_t)~0x08;
    } else if (g_test_fault==TEST_FAULT_D3_HIGH) {
        b|=0x08;
    }
    g_test_bus=b;
    g_test_mem[_test_cell(addr)]=b;
}

// Reads one byte, then writes.
static uint8_t _test_xchg(uint16_t addr, uint8_t b) {
    g_test_xchg_calls++;
    uint8_t r=(g_test_fault==TEST_FAULT_ABSENT)?g_test_bus:g_test_mem[_test_cell(addr)];
    _test_write(addr,b);
    return r;
}

// Runs one complete test.
static uint8_t _test_run(uint8_t fault, uint16_t step, ramtest_t* t) {
    memset(g_test_mem,0x5A,sizeof(g_test_mem));
    g_test_fault=fault;
    g_test_xchg_calls=0;
    ramtest_begin(t,_test_write,_test_xchg);
    uint8_t r;
    uint32_t guard=0;
    while ((r=ramtest_step(t,step))==RAMTEST_RUNNING) {
        if (++guard>2*TEST_MEM_SIZE) {
            return 0xFF;
        }
    }
    return r;
}

// Tells whether every cell reachable under the fault is zero.
static int _test_all_zero() {
    for (uint32_t a=0;a<TEST_MEM_SIZE;a++) {
        if (g_test_mem[_test_cell((uint16_t)a)]!=0) {
            return 0;
        }
    }
    return 1;
}
