// #######################################################################
// ###                                                                 ###
// ###                   Config Block (EEPROM 0..31)                   ###
// ###                                                                 ###
// #######################################################################
// Layout (fixed 32 bytes at EEPROM address 0):
//
//   0..1   magic 'M' 'L'
//   2      layout version (CONFIG_VERSION)
//   3      baud index (CONFIG_BAUD_*)
//   4      disk medium (CONFIG_MEDIUM_*)
//   5      soft serial (CONFIG_SERIAL_*)
//   6      DIR names per line (CONFIG_DIRCOLS_*)
//   7      console bits (CONFIG_CONSOLE_*)
//   8..29  reserved, 0x00 (an old block has 0 in 4..7: SD, off, 4, 8 bit)
//   30..31 CRC-16 over 0..29, little endian
//
// The CRC is avr-libc's _crc_ccitt_update (reflected polynomial 0x8408,
// init 0xFFFF, no final XOR; "123456789" gives 0x6F91).
//
// encode/decode/crc carry no AVR dependency, so the host unit tests link
// this module too; load/save exist on the AVR only.
#ifndef CONFIG_H
#define CONFIG_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Block ===
#define CONFIG_SIZE             32			// Bytes in EEPROM
#define CONFIG_VERSION          1			// Layout version

// === Baud indices ===
#define CONFIG_BAUD_9600        0			// Baud index: 9600 (factory default)
#define CONFIG_BAUD_115200      1			// Baud index: 115200
#define CONFIG_BAUD_COUNT       2			// Number of baud indices

// === Disk media ===
#define CONFIG_MEDIUM_SD        0			// SD card with FAT32 images (factory default)
#define CONFIG_MEDIUM_NOR       1			// SPI NOR flash on JP4
#define CONFIG_MEDIUM_COUNT     2			// Number of media

// === Soft serial on JP5 ===
#define CONFIG_SERIAL_OFF       0			// not used, JP5 pins stay inputs (factory default)
#define CONFIG_SERIAL_ON        1			// 9600 baud on JP5.2/JP5.3 as UR1:/UP1:
#define CONFIG_SERIAL_COUNT     2			// Number of states

// === DIR names per line (0 = factory, so old blocks stay valid) ===
#define CONFIG_DIRCOLS_4        0			// 4 names, 51 columns (DRI's count, factory default)
#define CONFIG_DIRCOLS_5        1			// 5 names, 64 columns
#define CONFIG_DIRCOLS_6        2			// 6 names, 77 columns
#define CONFIG_DIRCOLS_3        3			// 3 names, 38 columns (40-column terminal)
#define CONFIG_DIRCOLS_COUNT    4			// Number of choices

// === Console bits (CONIN/CONOUT mask) ===
#define CONFIG_CONSOLE_8BIT     0			// not masked (factory default)
#define CONFIG_CONSOLE_7BIT     1			// bit 7 cleared both ways
#define CONFIG_CONSOLE_COUNT    2			// Number of choices

/**
 * The settings, decoded.
 */
typedef struct {
    uint8_t baud;							// CONFIG_BAUD_*
    uint8_t medium;							// CONFIG_MEDIUM_* (byte 4: reserved and 0 before, so SD)
    uint8_t serial;							// CONFIG_SERIAL_* (byte 5: reserved and 0 before, so off)
    uint8_t dircols;						// CONFIG_DIRCOLS_* (byte 6: reserved and 0 before, so 4)
    uint8_t console7;						// CONFIG_CONSOLE_* (byte 7: reserved and 0 before, so 8 bit)
} config_t;

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Calculates the block CRC (see header).
 *
 * @param data (I) Bytes to check.
 * @param len (I) Number of bytes.
 * @return CRC-16.
 */
uint16_t config_crc(const uint8_t* data, uint8_t len);

/**
 * Sets the factory defaults (9600 baud).
 *
 * @param cfg (O) Settings to overwrite.
 */
void config_defaults(config_t* cfg);

/**
 * Decodes a block. Anything wrong (magic, version, CRC, value) yields the
 * factory defaults.
 *
 * @param block (I) CONFIG_SIZE bytes.
 * @param cfg (O) Decoded settings, or defaults.
 * @return 1 if the block was valid, 0 if defaults were set.
 */
uint8_t config_decode(const uint8_t* block, config_t* cfg);

/**
 * Encodes the settings into a complete block, CRC included.
 *
 * @param cfg (I) Settings.
 * @param block (O) CONFIG_SIZE bytes to fill.
 */
void config_encode(const config_t* cfg, uint8_t* block);

#ifdef __AVR__
/**
 * Reads the block from EEPROM and decodes it. Never writes the EEPROM.
 *
 * @param cfg (O) Settings, or defaults.
 * @return 1 if the EEPROM held a valid block.
 */
uint8_t config_load(config_t* cfg);

/**
 * Encodes and writes the block to EEPROM (only changed bytes).
 *
 * @param cfg (I) Settings.
 */
void config_save(const config_t* cfg);
#endif

#endif
