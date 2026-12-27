// #######################################################################
// ###                                                                 ###
// ###                   SRAM Test (no AVR dependency)                 ###
// ###                                                                 ###
// #######################################################################
// Two passes over all 64 KB:
//
//   1. write ramtest_pattern(addr) = lo ^ hi of the address
//   2. per address: read, compare, write 0x00
//
// The pattern changes with every single address bit, so a stuck or shorted
// address line reads back the value of its alias; over 64 KB every byte
// value occurs, so each data bit is seen at 0 and 1. After the first mismatch
// comparing stops, but clearing runs to the end: the memory is always zero
// afterwards.
//
// The test runs in steps so the caller can poll the console in between.
// Memory access goes through two function pointers (the host tests pass a
// simulated SRAM).
#ifndef RAMTEST_H
#define RAMTEST_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
#define RAMTEST_RUNNING         0			// not done yet
#define RAMTEST_OK              1			// done, no mismatch
#define RAMTEST_ERROR           2			// done, mismatch (see err_*)

/**
 * Writes one byte to the memory under test.
 *
 * @param addr (I) Address.
 * @param b (I) Byte.
 */
typedef void (*ramtest_write_t)(uint16_t addr, uint8_t b);

/**
 * Reads one byte and then writes another to the same address.
 *
 * @param addr (I) Address.
 * @param b (I) Byte written after the read.
 * @return Byte read.
 */
typedef uint8_t (*ramtest_xchg_t)(uint16_t addr, uint8_t b);

/**
 * State of one test run.
 */
typedef struct {
    ramtest_write_t write;					// memory access: write
    ramtest_xchg_t xchg;					// memory access: read, then write
    uint32_t pos;							// 0..65535 pass 1, 65536..131071 pass 2
    uint8_t error;							// 1 after the first mismatch
    uint16_t err_addr;						// first mismatch: address
    uint8_t err_wrote;						// first mismatch: pattern written
    uint8_t err_read;						// first mismatch: value read
} ramtest_t;

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Gets the test pattern of an address.
 *
 * @param addr (I) Address.
 * @return Low byte XOR high byte.
 */
uint8_t ramtest_pattern(uint16_t addr);

/**
 * Starts a test run.
 *
 * @param t (O) State to initialize.
 * @param w (I) Write function.
 * @param x (I) Read-then-write function.
 */
void ramtest_begin(ramtest_t* t, ramtest_write_t w, ramtest_xchg_t x);

/**
 * Runs the next bytes of the test.
 *
 * @param t (IO) State.
 * @param n (I) Number of bytes (memory accesses) for this step; 0 does
 *          nothing and returns the current state.
 * @return RAMTEST_RUNNING, or RAMTEST_OK/RAMTEST_ERROR once done.
 */
uint8_t ramtest_step(ramtest_t* t, uint16_t n);

#endif
