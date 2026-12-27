// #######################################################################
// ###                                                                 ###
// ###                   Property Store (EEPROM)                       ###
// ###                                                                 ###
// #######################################################################
// Named values behind the config block, set in the setup and used by the
// CCP through port $1A (ioreq.cpp):
//
//   EEPROM 32-1023   31 slots of 32 bytes
//   slot 0-7         key, 1-8 characters A-Z 0-9 _, NUL padded
//   slot 8-31        value, 1-24 characters $20-$7E, NUL padded, case kept
//
// A slot is occupied when bytes 0-7 are a well-formed key (key characters,
// then NUL padding); anything else - a fresh EEPROM ($FF), a deleted slot
// (all $00), bytes left by other firmware - is free and gets overwritten,
// so no signature is needed and no slot can become undeletable. A key
// exists at most once. The EEPROM is reached through two hooks (props_init), so the
// module runs on the host; nothing is cached in SRAM.
//
// Expansion (CCP command line): %NAME gives its value; an unknown name,
// one of nine or more key characters and a % without a name stay as typed
// (ERA %TMEP*.* must never run as ERA *.*); %% gives one %; no second
// pass. A result over 127 characters, or a line without a NUL in its 128
// bytes, leaves the line unchanged and is refused.
//
// PATH (reserved key): entries D[U] separated by ',', spaces around an
// entry ignored, drive letter A-D (the disks, DISK_COUNT) in either case,
// user 0-15 (none: 0). A malformed entry - also E-P, which CP/M could
// name but the BIOS has no disk for (a select error and a warm boot on
// every miss) - is skipped and the next well-formed one takes its index.
#ifndef PROPS_H
#define PROPS_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Geometry ===
#define PROPS_EEPROM_ADDR       32			// first slot, behind the config block
#define PROPS_COUNT             31			// slots
#define PROPS_SLOT              32			// bytes per slot
#define PROPS_KEY_LEN           8			// key characters, and the value's offset
#define PROPS_VALUE_LEN         24			// value characters
#define PROPS_LINE_MAX          127			// characters of a command line (INBUFF)
#define PROPS_NONE              0xFF		// no (further) slot

// === Characters ===
#define PROPS_CHR_EQ            '='			// between key and value
#define PROPS_CHR_FIRST         0x20		// lowest value character (space)
#define PROPS_CHR_LAST          0x7E		// highest value character (~)

// === Results of props_assign() ===
#define PROPS_OK                0			// stored or deleted
#define PROPS_ERR_KEY           1			// key empty, too long or a bad character
#define PROPS_ERR_NO_EQ         2			// no '='
#define PROPS_ERR_LONG          3			// value longer than PROPS_VALUE_LEN
#define PROPS_ERR_FULL          4			// a new key and no free slot
#define PROPS_ERR_NOT_FOUND     5			// deleting a key that is not there
#define PROPS_ERR_VALUE         6			// a value character outside $20-$7E

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Hook: reads EEPROM bytes.
 *
 * @param addr (I) EEPROM address.
 * @param buf (O) len bytes.
 * @param len (I) Bytes.
 */
typedef void (*props_read_t)(uint16_t addr, uint8_t* buf, uint8_t len);

/**
 * Hook: writes EEPROM bytes.
 *
 * @param addr (I) EEPROM address.
 * @param buf (I) len bytes.
 * @param len (I) Bytes.
 */
typedef void (*props_write_t)(uint16_t addr, const uint8_t* buf, uint8_t len);

/**
 * Sets the EEPROM hooks.
 *
 * @param rd (I) Reads.
 * @param wr (I) Writes (only changed bytes, eeprom_update_block).
 */
void props_init(props_read_t rd, props_write_t wr);

/**
 * Counts the occupied slots.
 *
 * @return 0..PROPS_COUNT.
 */
uint8_t props_count();

/**
 * Gives the next occupied slot.
 *
 * @param from (I) The index last returned, PROPS_NONE to start.
 * @param slot (O) PROPS_SLOT bytes.
 * @return The index, or PROPS_NONE when there is no further slot.
 */
uint8_t props_walk(uint8_t from, uint8_t* slot);

/**
 * Looks a key up.
 *
 * @param key (I) Key, NUL terminated.
 * @param slot (O) PROPS_SLOT bytes when found.
 * @return The index, or PROPS_NONE.
 */
uint8_t props_find(const char* key, uint8_t* slot);

/**
 * Sets or deletes a property from a "NAME=VALUE" / "NAME=" line.
 *
 * @param line (I) NUL terminated; the key must be upper case already.
 * @return PROPS_OK or PROPS_ERR_*; on an error the store is unchanged.
 */
uint8_t props_assign(const char* line);

/**
 * Expands every %NAME of a command line, in place.
 *
 * @param line (IO) NUL terminated, a buffer of PROPS_LINE_MAX+1 bytes.
 * @return 1 when done, 0 when the result is too long (line unchanged).
 */
uint8_t props_expand(uint8_t* line);

/**
 * Gives one entry of PATH.
 *
 * @param n (I) Index of the well-formed entry.
 * @param drive (O) 0-15 (A-P) when it exists.
 * @param user (O) 0-15 when it exists.
 * @return 1 when entry n exists.
 */
uint8_t props_path(uint8_t n, uint8_t* drive, uint8_t* user);

#endif
