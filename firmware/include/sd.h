// #######################################################################
// ###                                                                 ###
// ###             SD Card over SPI (SDHC/SDXC, CS = PB1)              ###
// ###                                                                 ###
// #######################################################################
// SPI mode, block addressing, 512-byte blocks. The card shares SPI with
// both MCP23S17: every access saves SPCR/SPSR, runs at the SD clock and
// restores the expanders' 10 MHz afterwards. Reads are checked with the
// card's CRC16. The activity LED is on during each transfer.
//
// Bench (2026-12-26): Catalex v1.0 module, MISO through 2.2 kOhm because its
// level shifter drives MISO even with CS high; clean up to 1.25 MHz.
#ifndef SD_H
#define SD_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Results of sd_init() ===
#define SD_OK                   0			// card ready
#define SD_ERR_NOCARD           1			// no answer to CMD0
#define SD_ERR_CMD8             2			// no SD 2.0 card (CMD8 echo missing)
#define SD_ERR_ACMD41           3			// not ready within SD_INIT_MS
#define SD_ERR_SDSC             4			// byte-addressed card (<= 2 GB), not supported
#define SD_ERR_CSD              5			// CSD unreadable or not version 2

// === Geometry ===
#define SD_BLOCK_SIZE           512			// bytes per block

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Brings the card into SPI mode and reads its size.
 *
 * Starts with clocks and CMD0 every time: a reset of the controller does
 * not reset the card, which may still be in the middle of an earlier init.
 *
 * @param blocks (O) Capacity in 512-byte blocks (0 on an error).
 * @return SD_OK or SD_ERR_*.
 */
uint8_t sd_init(uint32_t* blocks);

/**
 * Reads one block (CRC16 checked, up to three tries).
 *
 * @param lba (I) Block number.
 * @param buf (O) SD_BLOCK_SIZE bytes.
 * @return 1 = ok, 0 = error.
 */
uint8_t sd_read(uint32_t lba, uint8_t* buf);

/**
 * Writes one block and waits until the card has stored it.
 *
 * @param lba (I) Block number.
 * @param buf (I) SD_BLOCK_SIZE bytes (not changed).
 * @return 1 = ok, 0 = error.
 */
uint8_t sd_write(uint32_t lba, uint8_t* buf);

#endif
