// #######################################################################
// ###                                                                 ###
// ###             CP/M Disks A:-D: on the SD Card Images              ###
// ###                                                                 ###
// #######################################################################
// Maps a CP/M sector (disk, track, sector of 128 bytes) to a 512-byte SD
// block of its image and keeps one block in a buffer (write-back): writes
// change the buffer and mark it dirty; it goes back to the card when
// another block is needed, on disk_sync(), and after DISK_IDLE_MS without
// any disk access (disk_idle() from the run loop). A block whose write-back
// failed DISK_WB_TRIES times (disk.cpp) is dropped and reported, so a
// lasting refusal does not stop every later access. Blocks are read and
// written through function pointers, so the module runs on the host.
#ifndef DISK_H
#define DISK_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Geometry ===
#define DISK_COUNT              4			// A: .. D:
#define DISK_TRACKS             1024		// tracks per disk
#define DISK_SECTORS            32			// sectors per track
#define DISK_SECTOR_SIZE        128			// bytes per CP/M sector
#define DISK_BLOCK_SIZE         512			// bytes per SD block

// === Write-back ===
#define DISK_IDLE_MS            1000		// flush after this long without access

// === Status of the last operation ===
#define DISK_OK                 0			// done
#define DISK_ERR_SD             1			// the card failed
#define DISK_ERR_NODISK         2			// no such disk or no image
#define DISK_ERR_RANGE          3			// track or sector out of range

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Hook: reads or writes one 512-byte SD block.
 *
 * @param lba (I) Block number.
 * @param buf (IO) 512 bytes.
 * @return 1 = ok, 0 = error.
 */
typedef uint8_t (*disk_blk_t)(uint32_t lba, uint8_t* buf);

/**
 * Sets the block hooks and the image start blocks, empties the buffer.
 *
 * @param rd (I) Block read.
 * @param wr (I) Block write.
 * @param start (I) DISK_COUNT first blocks; 0 = no image for that disk.
 */
void disk_init(disk_blk_t rd, disk_blk_t wr, const uint32_t* start);

/**
 * Gives the 512-byte block buffer (fat_find() uses it once at boot, before disk_init()).
 *
 * @return The buffer.
 */
uint8_t* disk_buffer();

/**
 * Selects the disk and sets the status (DISK_ERR_NODISK without an image).
 *
 * @param d (I) 0 = A: .. 3 = D:.
 */
void disk_select(uint8_t d);

/**
 * Gives the selected disk.
 *
 * @return Disk number.
 */
uint8_t disk_get_disk();

/**
 * Sets the track.
 *
 * @param t (I) Track.
 */
void disk_track(uint16_t t);

/**
 * Gives the track.
 *
 * @return Track.
 */
uint16_t disk_get_track();

/**
 * Sets the sector.
 *
 * @param s (I) Sector.
 */
void disk_sector(uint16_t s);

/**
 * Gives the sector.
 *
 * @return Sector.
 */
uint16_t disk_get_sector();

/**
 * Reads the selected sector.
 *
 * @param dst (O) DISK_SECTOR_SIZE bytes; untouched on an error.
 * @return DISK_OK or DISK_ERR_*.
 */
uint8_t disk_read(uint8_t* dst);

/**
 * Writes the selected sector (into the buffer; the card follows later).
 *
 * @param src (I) DISK_SECTOR_SIZE bytes.
 * @return DISK_OK or DISK_ERR_*.
 */
uint8_t disk_write(const uint8_t* src);

/**
 * Writes the buffer back to the card if it is dirty.
 *
 * @return DISK_OK or DISK_ERR_SD.
 */
uint8_t disk_sync();

/**
 * Flushes the buffer after DISK_IDLE_MS without disk access; call it often.
 *
 * @param now_ms (I) Current time in ms.
 */
void disk_idle(uint32_t now_ms);

/**
 * Gives the status of the last operation.
 *
 * @return DISK_OK or DISK_ERR_*.
 */
uint8_t disk_status();

#endif
