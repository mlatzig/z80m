// #######################################################################
// ###                                                                 ###
// ###            I/O Requests of the Z80 (Port Semantics)             ###
// ###                                                                 ###
// #######################################################################
// What an IN or OUT of the Z80 does, without any bus handling: bus.cpp
// reads the port number and the data byte, this module answers. The
// console is reached through three hooks, the soft serial (UR1:/UP1:)
// through three more set by ioreq_ser() - without that call its ports read
// as off - and the disks through disk.cpp (whose card access is hooked as
// well), so the module runs on the host. The soft serial ports $04 and $0F
// answer like the console's $02 and $01 (IOREQ_CONSTAT_*, IOREQ_CONSOLE_EMPTY).
//
// Uptime: milliseconds since the controller started, 32 bit (wraps after
// about 49 days). IN $10 takes a reading into a latch of its own and gives
// the low byte, $11-$13 give the other bytes of that same reading; the
// scratchpad is not touched, so it can never meet a sector on its way.
//
// Properties: OUT $1A runs an action on the scratchpad (EXPAND, PATH
// entry n), IN $1A gives its status until the next OUT; before any OUT it
// reads IOREQ_PROPS_FAIL.
//
// Unknown ports read IOREQ_DEFAULT and ignore writes. Rule for every later
// status port: success is $00, so an unserved port never reads as success.
#ifndef IOREQ_H
#define IOREQ_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Ports ===
#define IOREQ_PORT_CONSOLE      0x01		// IN: next RX byte or $00, OUT: TX byte
#define IOREQ_PORT_CONSTAT      0x02		// IN: $FF if a byte waits, else $00
#define IOREQ_PORT_SER_ON       0x03		// IN: soft serial $00 on, $01 off (setup)
#define IOREQ_PORT_SER_STAT     0x04		// IN: soft serial $FF a byte waits, $00 none
#define IOREQ_PORT_CPM_BLOCK    0x05		// OUT n: block n of CCP+BDOS -> scratchpad
#define IOREQ_PORT_DISK_SYNC    0x06		// OUT: write the disk buffer back
#define IOREQ_PORT_DISK_IO      0x08		// IN: read sector -> scratchpad, gives status; OUT: write
#define IOREQ_PORT_DISK_SELECT  0x09		// OUT/IN: disk 0-3
#define IOREQ_PORT_DISK_TRK_HI  0x0A		// OUT/IN: track high byte (latched)
#define IOREQ_PORT_DISK_TRK_LO  0x0B		// OUT/IN: track low byte (takes the track)
#define IOREQ_PORT_DISK_SEC_HI  0x0C		// OUT/IN: sector high byte (latched)
#define IOREQ_PORT_DISK_SEC_LO  0x0D		// OUT/IN: sector low byte (takes the sector)
#define IOREQ_PORT_DISK_STATUS  0x0E		// IN: status of the last disk operation (DISK_*)
#define IOREQ_PORT_SER          0x0F		// IN: soft serial byte ($00 none), OUT: send
#define IOREQ_PORT_UPTIME0      0x10		// IN: takes a new uptime reading, gives bits 0-7
#define IOREQ_PORT_UPTIME1      0x11		// IN: bits 8-15 of the last reading
#define IOREQ_PORT_UPTIME2      0x12		// IN: bits 16-23 of the last reading
#define IOREQ_PORT_UPTIME3      0x13		// IN: bits 24-31 of the last reading
#define IOREQ_PORT_PROPS        0x1A		// OUT: property action, IN: its status (props.cpp)
#define IOREQ_PORT_BUF          0x80		// $80-$FF: scratchpad

// === Unserved port ===
#define IOREQ_DEFAULT           0xFF		// IN of a port nobody serves

// === Console [$01] ===
#define IOREQ_CONSOLE_EMPTY     0x00		// IN with nothing waiting

// === Console status [$02] ===
#define IOREQ_CONSTAT_READY     0xFF		// IN: a byte waits
#define IOREQ_CONSTAT_EMPTY     0x00		// IN: nothing waits

// === Soft serial on [$03] ===
#define IOREQ_SER_ON            0x00		// IN: in use (status rule: $00 = success)
#define IOREQ_SER_OFF           0x01		// IN: off in the setup

// === Properties [$1A] ===
#define IOREQ_PROPS_ACT_EXPAND  0x00		// OUT: expand the command line in the scratchpad
#define IOREQ_PROPS_ACT_PATH    0x80		// OUT $80+n (n 0-127): PATH entry n -> scratchpad 0 drive, 1 user

#define IOREQ_PROPS_OK          0x00		// IN: the last action succeeded
#define IOREQ_PROPS_FAIL        0x01		// IN: too long / no such entry / no action yet

// === Scratchpad [$80-$FF] ===
#define IOREQ_BUF_SIZE          128			// bytes

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Hook: takes one received byte.
 *
 * @return Byte, or -1 if nothing is waiting.
 */
typedef int16_t (*ioreq_getc_t)();

/**
 * Hook: tells whether a received byte is waiting.
 *
 * @return 1 if a byte is waiting.
 */
typedef uint8_t (*ioreq_ready_t)();

/**
 * Hook: sends one byte.
 *
 * @param b (I) Byte.
 */
typedef void (*ioreq_putc_t)(uint8_t b);

/**
 * Hook: copies one IOREQ_BUF_SIZE block of CCP+BDOS (the warm boot image).
 *
 * @param n (I) Block number.
 * @param dst (O) IOREQ_BUF_SIZE bytes.
 * @return 1 = block exists, 0 = n out of range (dst untouched).
 */
typedef uint8_t (*ioreq_cpm_t)(uint8_t n, uint8_t* dst);

/**
 * Hook: gives the uptime.
 *
 * @return Milliseconds since the start.
 */
typedef uint32_t (*ioreq_ms_t)();

/**
 * Sets the hooks and clears the scratchpad.
 *
 * @param getc (I) Takes a received byte.
 * @param ready (I) Tells whether a byte is waiting.
 * @param putc (I) Sends a byte.
 * @param cpm (I) Copies a block of CCP+BDOS.
 * @param ms (I) Gives the uptime.
 */
void ioreq_init(ioreq_getc_t getc, ioreq_ready_t ready, ioreq_putc_t putc, ioreq_cpm_t cpm, ioreq_ms_t ms);

/**
 * Connects the soft serial (CP/M UR1:/UP1:); without this call its ports
 * act as switched off.
 *
 * @param on (I) 1 = in use.
 * @param getc (I) Takes a received byte (-1 = none).
 * @param ready (I) Tells whether a byte waits.
 * @param putc (I) Sends a byte.
 */
void ioreq_ser(uint8_t on, ioreq_getc_t getc, ioreq_ready_t ready, ioreq_putc_t putc);

/**
 * Answers an IN of the Z80.
 *
 * @param port (I) Port number (A0-A7).
 * @return Byte for the data bus.
 */
uint8_t ioreq_in(uint8_t port);

/**
 * Takes an OUT of the Z80.
 *
 * @param port (I) Port number (A0-A7).
 * @param b (I) Byte from the data bus.
 */
void ioreq_out(uint8_t port, uint8_t b);

#endif
