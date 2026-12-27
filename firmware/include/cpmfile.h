// #######################################################################
// ###                                                                 ###
// ###                 One File onto a CP/M Disk (Install)             ###
// ###                                                                 ###
// #######################################################################
// Writes one file to user 0 of a Z80M disk through the disk module, the
// way the BIOS sees the disk: DISK_TRACKS tracks x DISK_SECTORS sectors,
// no system tracks, 4 KB blocks (one block = one track), the directory of
// 1024 entries in the first 8 blocks, 8 16-bit block numbers per entry,
// EXM 1 (one entry holds 32 KB). The last record is padded with ^Z.
//
// An existing file of the same name (user 0, attribute bits ignored) is
// replaced. A full directory or disk is refused before anything is
// written. The data goes into blocks no file uses first and into the old
// file's blocks only when those do not suffice, so a card failing while
// the data is written leaves the old file intact (unless the disk was
// that full). The directory is changed in one pass at the end.
//
// Used at boot to install XR.COM and XS.COM from the flash.
#ifndef CPMFILE_H
#define CPMFILE_H 1

#include "disk.h"

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Disk format (the BIOS DPB) ===
#define CPMFILE_BLOCK_COUNT     DISK_TRACKS	// DSM + 1 (a block is a track)
#define CPMFILE_BLOCK_RECORDS   DISK_SECTORS	// records per 4 KB block
#define CPMFILE_DIR_BLOCK_COUNT 8			// AL0 = $FF: blocks 0-7 hold the directory
#define CPMFILE_ENTRY_COUNT     1024		// DRM + 1

// === Directory entry ===
#define CPMFILE_ENTRY_SIZE      32			// bytes per entry
#define CPMFILE_ENTRY_BLOCKS    8			// block numbers per entry
#define CPMFILE_ENTRY_RECORDS   256			// records per entry (EXM 1)
#define CPMFILE_EXTENT_RECORDS  128			// records per logical extent
#define CPMFILE_ENTRY_EXTENTS   2			// logical extents per entry
#define CPMFILE_OFS_USER        0			// user number, CPMFILE_USER_FREE = free
#define CPMFILE_OFS_NAME        1			// CPMFILE_NAME_LEN name bytes
#define CPMFILE_OFS_TYPE        9			// first byte of the type (R/O attribute)
#define CPMFILE_OFS_EX          12			// extent, low 5 bits
#define CPMFILE_OFS_S2          14			// extent, high bits
#define CPMFILE_OFS_RC          15			// records in the last extent
#define CPMFILE_OFS_AL          16			// block numbers, low byte first
#define CPMFILE_AL_SIZE         2			// bytes per block number
#define CPMFILE_EX_MASK         0x1F		// EX holds the low 5 bits
#define CPMFILE_S2_SHIFT        5			// S2 holds the bits above them
#define CPMFILE_NAME_LEN        11			// 8 + 3, space padded, upper case
#define CPMFILE_ATTR_BIT        0x80		// attribute bit of a name byte

// === Values ===
#define CPMFILE_USER0           0			// the user the file goes to
#define CPMFILE_USER_FREE       0xE5		// user byte of a free entry
#define CPMFILE_EOF             0x1A		// pads the last record

// === Results ===
#define CPMFILE_OK              0			// file written
#define CPMFILE_ERR_DIR         1			// not enough free directory entries
#define CPMFILE_ERR_FULL        2			// not enough free blocks
#define CPMFILE_ERR_DISK        3			// no such disk or a card error

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Hook: copies file bytes (memcpy_P for data in the flash).
 *
 * @param dst (O) Destination in SRAM.
 * @param src (I) Source.
 * @param n (I) Number of bytes, 1..DISK_SECTOR_SIZE.
 */
typedef void (*cpmfile_copy_t)(uint8_t* dst, const uint8_t* src, uint8_t n);

/**
 * Writes one file to user 0 of a disk, replacing a file of the same name.
 *
 * @param disk (I) 0 = A: .. 3 = D:.
 * @param name (I) CPMFILE_NAME_LEN bytes in SRAM, e.g. "XR      COM".
 * @param data (I) File contents (read through copy).
 * @param size (I) Bytes.
 * @param copy (I) Reads the contents.
 * @return CPMFILE_OK or CPMFILE_ERR_*.
 */
uint8_t cpmfile_put(uint8_t disk, const char* name, const uint8_t* data, uint16_t size, cpmfile_copy_t copy);

/**
 * Makes sure one block is held by a directory entry of its own (no data
 * written): the spare sector of the NOR flash on D:. An entry of that user
 * and name holding the block is kept; else one is written into the first
 * free slot.
 *
 * @param disk (I) 0 = A: .. 3 = D:.
 * @param user (I) User byte of the entry (e.g. $1F: no CCP command sees it).
 * @param name (I) CPMFILE_NAME_LEN bytes in SRAM.
 * @param block (I) The block.
 * @return CPMFILE_OK, CPMFILE_ERR_FULL (another entry holds the block),
 *         CPMFILE_ERR_DIR or CPMFILE_ERR_DISK.
 */
uint8_t cpmfile_reserve(uint8_t disk, uint8_t user, const char* name, uint16_t block);

#endif
