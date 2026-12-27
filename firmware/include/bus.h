// #######################################################################
// ###                                                                 ###
// ###            Z80 Bus: Loading, Start, I/O Request Loop            ###
// ###                                                                 ###
// #######################################################################
// An IN or OUT of the Z80 sets the WAIT flip-flop (IC5), so the Z80 waits
// in T_W with /IOREQ low. The controller reads A0-A7 over expander dev 0,
// takes /WR as the direction, lets ioreq.cpp answer, and ends the wait with
// a low pulse on PB0.
#ifndef BUS_H
#define BUS_H 1

#include "ioreq.h"

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Memory map ===
#define BUS_RESET_VECTOR        0x0000		// the Z80 starts here after RESET
#define BUS_MONITOR_START       0xD000		// load and start address of the monitor
#define BUS_BIOS_START          0xFA00		// start address of CP/M (BIOS cold boot)

// === CP/M image (CPM_BIN: CCP+BDOS, then the BIOS) ===
#define BUS_CPM_START           0xE300		// load address (CCP)
#define BUS_CPM_BLOCK_SIZE      IOREQ_BUF_SIZE	// warm boot block = the scratchpad
// warm boot blocks: CCP+BDOS, BUS_CPM_START up to the BIOS (46)
#define BUS_CPM_BLOCK_COUNT     ((BUS_BIOS_START-BUS_CPM_START)/BUS_CPM_BLOCK_SIZE)

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Loads the monitor to BUS_MONITOR_START and writes JP BUS_MONITOR_START to BUS_RESET_VECTOR.
 *
 * The Z80 must be held in RESET (port_init()); it stays there.
 */
void bus_load_monitor();

/**
 * Loads CP/M (CCP+BDOS+BIOS) to BUS_CPM_START and writes JP BUS_BIOS_START to BUS_RESET_VECTOR.
 *
 * The Z80 must be held in RESET (port_init()); it stays there.
 */
void bus_load_cpm();

/**
 * Releases the Z80 and serves its I/O requests for good.
 *
 * Once per millisecond /HALT is read; a halted Z80 is reported with the
 * number of requests served, then the watchdog restarts the board.
 */
void bus_run() __attribute__((noreturn));

#endif
