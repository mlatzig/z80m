// #######################################################################
// ###                                                                 ###
// ###               SPI NOR Flash on JP4 (the Four Disks)             ###
// ###                                                                 ###
// #######################################################################
// A 128 Mbit (or larger, used as 128 Mbit in 3-byte address mode) Winbond
// or Macronix SPI NOR flash instead of the SD card: the four CP/M disks of
// 4 MB lie one after the other, disk d at byte d x 4 MB, no file system.
// nor_read()/nor_write() are the 512-byte block hooks of disk.cpp; their
// block numbers start at NOR_LBA_FIRST because disk.cpp takes a start
// block of 0 as "no disk".
//
// Writing a block: when the new data only clears bits of the old (an
// erased area, the common case for new files), the two pages are
// programmed in place. Otherwise the 4 KB sector is copied into the spare
// sector (the last one, block 1023 of D:, held by a hidden directory
// entry) with the new block put in, the sector is erased and copied back.
// Every page is read back after programming. If the copy back fails (a
// timeout, a page that reads back wrong), the spare keeps the sector's
// good content: reads of that sector go to the spare, and the next write
// puts it back before anything else uses the spare. A power loss during
// a copy leaves the content only in the spare (not recovered at start).
//
// SPI, chip select and the time come through hooks, so the module runs
// on the host against a simulated flash.
#ifndef NOR_H
#define NOR_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Geometry ===
#define NOR_SIZE                0x1000000UL	// bytes used: 16 MB (the lower 128 Mbit)
#define NOR_DISK_SIZE           0x400000UL	// bytes per CP/M disk: 4 MB
#define NOR_BLOCK_SIZE          512			// bytes per disk.cpp block
#define NOR_LBA_FIRST           1			// block number of flash byte 0
#define NOR_DISK_BLOCKS         (NOR_DISK_SIZE/NOR_BLOCK_SIZE)	// 8192
#define NOR_SPARE_SIZE          4096UL		// erase sector = one CP/M block
#define NOR_SPARE_ADDR          (NOR_SIZE-NOR_SPARE_SIZE)	// the spare sector: the last one

// === Results of nor_init() ===
#define NOR_OK                  0			// flash ready
#define NOR_ERR_ID              1			// no supported JEDEC ID
#define NOR_ERR_MODE            2			// stuck in 4-byte address mode
#define NOR_ERR_PROTECT         3			// block protection cannot be cleared

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Hook: one SPI byte out and in.
 *
 * @param b (I) Byte out.
 * @return Byte in.
 */
typedef uint8_t (*nor_spi_t)(uint8_t b);

/**
 * Hook: chip select.
 *
 * @param on (I) 1 = select, 0 = release.
 */
typedef void (*nor_cs_t)(uint8_t on);

/**
 * Hook: time.
 *
 * @return Milliseconds.
 */
typedef uint32_t (*nor_ms_t)();

/**
 * Sets the hooks, resets the flash, checks its ID, leaves 4-byte mode and
 * clears the block protection.
 *
 * @param spi (I) SPI byte.
 * @param cs (I) Chip select.
 * @param ms (I) Time.
 * @param id (O) JEDEC ID (manufacturer, type, capacity), also on an error.
 * @return NOR_OK or NOR_ERR_*.
 */
uint8_t nor_init(nor_spi_t spi, nor_cs_t cs, nor_ms_t ms, uint32_t* id);

/**
 * Reads one block (disk_blk_t).
 *
 * @param lba (I) Block number, from NOR_LBA_FIRST.
 * @param buf (O) NOR_BLOCK_SIZE bytes.
 * @return 1 = ok, 0 = out of range.
 */
uint8_t nor_read(uint32_t lba, uint8_t* buf);

/**
 * Writes one block (disk_blk_t): in place or through the spare sector.
 *
 * @param lba (I) Block number, from NOR_LBA_FIRST.
 * @param buf (I) NOR_BLOCK_SIZE bytes.
 * @return 1 = ok, 0 = out of range, the spare sector, copies locked, the
 *         flash did not finish in time or a page reads back different.
 */
uint8_t nor_write(uint32_t lba, uint8_t* buf);

/**
 * Erases the 16 MB and writes the four empty directories ($E5).
 *
 * @param progress (I) Called every 1 MB (or NULL).
 * @return 1 = ok, 0 = the flash did not finish in time.
 */
uint8_t nor_format(void (*progress)());

/**
 * Tells whether the flash is unformatted (A:'s first directory record and
 * the spare sector all $FF).
 *
 * @return 1 if unformatted.
 */
uint8_t nor_blank();

/**
 * Locks or unlocks the copies through the spare sector.
 *
 * @param locked (I) 1 = refuse every write that needs a copy (the spare
 *                   block is held by a file).
 */
void nor_spare_lock(uint8_t locked);

#endif
