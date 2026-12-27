// #######################################################################
// ###                                                                 ###
// ###           FAT32 (read only): Finding the Disk Images            ###
// ###                                                                 ###
// #######################################################################
// Looks for CPMA.DSK .. CPMD.DSK in the root directory of a FAT32 card
// (MBR with a FAT32 partition, or a "superfloppy" without MBR) and gives
// the first block of each. An image must be exactly FAT_IMAGE_BYTES long
// and stored in consecutive clusters; after that the disk layer reaches
// any sector by plain arithmetic. Blocks are read through a function
// pointer, so the module runs on the host against a simulated card.
#ifndef FAT_H
#define FAT_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Images ===
#define FAT_IMAGES              4			// CPMA.DSK .. CPMD.DSK
#define FAT_IMAGE_BYTES         4194304UL	// 1024 tracks x 32 sectors x 128 bytes

// === Results of fat_find() ===
#define FAT_OK                  0			// FAT32 found (images may still be missing)
#define FAT_ERR_READ            1			// a block could not be read
#define FAT_ERR_NOFAT           2			// no FAT32 file system

// === State of one image ===
#define FAT_IMG_OK              0			// found, start block valid
#define FAT_IMG_MISSING         1			// no such file
#define FAT_IMG_SIZE            2			// size is not FAT_IMAGE_BYTES
#define FAT_IMG_FRAGMENTED      3			// clusters not consecutive

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Hook: reads one 512-byte block of the card.
 *
 * @param lba (I) Block number.
 * @param buf (O) 512 bytes.
 * @return 1 = ok, 0 = error.
 */
typedef uint8_t (*fat_read_t)(uint32_t lba, uint8_t* buf);

/**
 * Finds the disk images.
 *
 * @param rd (I) Block read function.
 * @param buf (IO) 512-byte work buffer; its content is undefined after the call.
 * @param start (O) FAT_IMAGES first blocks (0 where the state is not FAT_IMG_OK).
 * @param state (O) FAT_IMAGES states FAT_IMG_*.
 * @return FAT_OK or FAT_ERR_*.
 */
uint8_t fat_find(fat_read_t rd, uint8_t* buf, uint32_t* start, uint8_t* state);

#endif
