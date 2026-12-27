// #######################################################################
// ###                                                                 ###
// ###                 One File onto a CP/M Disk (Install)             ###
// ###                                                                 ###
// #######################################################################
#include "cpmfile.h"

#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Block bitmaps (one bit per block) ===
#define CPMFILE_MAP_SHIFT       3			// block >> 3 = byte of the bitmap
#define CPMFILE_MAP_BIT_MASK    0x07		// block & 7 = bit in that byte
#define CPMFILE_MAP_BYTES       (CPMFILE_BLOCK_COUNT>>CPMFILE_MAP_SHIFT)

// === Directory ===
#define CPMFILE_DIR_SECTORS     (CPMFILE_DIR_BLOCK_COUNT*CPMFILE_BLOCK_RECORDS)
#define CPMFILE_ENTRIES_PER_SECTOR (DISK_SECTOR_SIZE/CPMFILE_ENTRY_SIZE)
#define CPMFILE_ATTR_MASK       ((uint8_t)~CPMFILE_ATTR_BIT)	// name byte without attribute

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Selects the sector with the linear record number rec.
 *
 * @param rec (I) Record number on the disk (track * DISK_SECTORS + sector).
 */
static void _cpmfile_at(uint16_t rec);

/**
 * Tells whether an entry belongs to the file (that user, same name).
 *
 * @param e (I) Directory entry.
 * @param user (I) User byte.
 * @param name (I) CPMFILE_NAME_LEN bytes.
 * @return 1 if it does.
 */
static uint8_t _cpmfile_mine(const uint8_t* e, uint8_t user, const char* name);

/**
 * Gives block number j of an entry.
 *
 * @param e (I) Directory entry.
 * @param j (I) 0..CPMFILE_ENTRY_BLOCKS-1.
 * @return Block number (0 = none).
 */
static uint16_t _cpmfile_block(const uint8_t* e, uint8_t j);

/**
 * Tells whether a block is set in a bitmap.
 *
 * @param map (I) Bitmap.
 * @param b (I) Block.
 * @return Non-zero if set.
 */
static uint8_t _cpmfile_test(const uint8_t* map, uint16_t b);

/**
 * Sets a block in a bitmap.
 *
 * @param map (IO) Bitmap.
 * @param b (I) Block.
 */
static void _cpmfile_set(uint8_t* map, uint16_t b);

/**
 * Gives the next block for the file: first the blocks no file uses, then
 * the blocks of the old file. Pass 2 and pass 3 call it the same way, so
 * both see the same blocks in the same order.
 *
 * @param used (I) Blocks of the other files and the directory.
 * @param old (I) Blocks of the old file.
 * @param cursor (IO) Position, 0 at the start (0..2 x CPMFILE_BLOCK_COUNT).
 * @return The block.
 */
static uint16_t _cpmfile_alloc(const uint8_t* used, const uint8_t* old, uint16_t* cursor);

/**
 * Builds directory entry x of the file.
 *
 * @param e (O) The CPMFILE_ENTRY_SIZE bytes.
 * @param name (I) CPMFILE_NAME_LEN bytes.
 * @param x (I) Entry number of the file (0 = first).
 * @param records (I) Records of the whole file.
 * @param used (I) Blocks of the other files and the directory.
 * @param old (I) Blocks of the old file.
 * @param cursor (IO) Allocation position (see _cpmfile_alloc()).
 */
static void _cpmfile_entry(uint8_t* e, const char* name, uint16_t x, uint16_t records, const uint8_t* used, const uint8_t* old, uint16_t* cursor);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Writes one file to user 0 of a disk, replacing a file of the same name.
uint8_t cpmfile_put(uint8_t disk, const char* name, const uint8_t* data, uint16_t size, cpmfile_copy_t copy) {
    uint8_t used[CPMFILE_MAP_BYTES];
    uint8_t old[CPMFILE_MAP_BYTES];
    uint8_t sec[DISK_SECTOR_SIZE];

    disk_select(disk);
    if (disk_status()!=DISK_OK) {
        return CPMFILE_ERR_DISK;
    }

    // pass 1: blocks of the other files, of the old file, free entries
    memset(used,0,sizeof(used));
    memset(old,0,sizeof(old));
    for (uint16_t b=0;b<CPMFILE_DIR_BLOCK_COUNT;b++) {
        _cpmfile_set(used,b);
    }
    uint16_t free_entries=0;
    for (uint16_t s=0;s<CPMFILE_DIR_SECTORS;s++) {
        _cpmfile_at(s);
        if (disk_read(sec)!=DISK_OK) {
            return CPMFILE_ERR_DISK;
        }
        for (uint8_t k=0;k<CPMFILE_ENTRIES_PER_SECTOR;k++) {
            const uint8_t* e=&sec[k*CPMFILE_ENTRY_SIZE];
            if (e[CPMFILE_OFS_USER]==CPMFILE_USER_FREE) {
                free_entries++;
                continue;
            }
            uint8_t mine=_cpmfile_mine(e,CPMFILE_USER0,name);
            free_entries+=mine;
            for (uint8_t j=0;j<CPMFILE_ENTRY_BLOCKS;j++) {
                uint16_t b=_cpmfile_block(e,j);
                if ((b>0)&&(b<CPMFILE_BLOCK_COUNT)) {
                    _cpmfile_set(mine?old:used,b);
                }
            }
        }
    }
    uint16_t records=(uint16_t)((size+(uint32_t)DISK_SECTOR_SIZE-1)/DISK_SECTOR_SIZE);
    uint16_t blocks=(uint16_t)((records+CPMFILE_BLOCK_RECORDS-1)/CPMFILE_BLOCK_RECORDS);
    uint16_t entries=(records==0)?1:(uint16_t)((records+CPMFILE_ENTRY_RECORDS-1)/CPMFILE_ENTRY_RECORDS);
    uint16_t free_blocks=0;
    for (uint16_t b=0;b<CPMFILE_BLOCK_COUNT;b++) {
        free_blocks+=!_cpmfile_test(used,b);
    }
    if (entries>free_entries) {
        return CPMFILE_ERR_DIR;
    }
    if (blocks>free_blocks) {
        return CPMFILE_ERR_FULL;
    }

    // pass 2: the data
    uint16_t rec=0;
    uint16_t cursor=0;
    while (rec<records) {
        uint16_t b=_cpmfile_alloc(used,old,&cursor);
        for (uint8_t r=0;(r<CPMFILE_BLOCK_RECORDS)&&(rec<records);r++,rec++) {
            uint16_t ofs=(uint16_t)(rec*DISK_SECTOR_SIZE);
            uint16_t left=(uint16_t)(size-ofs);
            uint8_t n=(left>DISK_SECTOR_SIZE)?(uint8_t)DISK_SECTOR_SIZE:(uint8_t)left;
            copy(sec,data+ofs,n);
            memset(&sec[n],CPMFILE_EOF,DISK_SECTOR_SIZE-n);
            _cpmfile_at((uint16_t)(b*CPMFILE_BLOCK_RECORDS+r));
            if (disk_write(sec)!=DISK_OK) {
                return CPMFILE_ERR_DISK;
            }
        }
    }

    // pass 3: the old entries go, the new ones take the first free slots
    uint16_t x=0;
    cursor=0;
    for (uint16_t s=0;s<CPMFILE_DIR_SECTORS;s++) {
        _cpmfile_at(s);
        if (disk_read(sec)!=DISK_OK) {
            return CPMFILE_ERR_DISK;
        }
        uint8_t changed=0;
        for (uint8_t k=0;k<CPMFILE_ENTRIES_PER_SECTOR;k++) {
            uint8_t* e=&sec[k*CPMFILE_ENTRY_SIZE];
            if (_cpmfile_mine(e,CPMFILE_USER0,name)) {
                e[CPMFILE_OFS_USER]=CPMFILE_USER_FREE;
                changed=1;
            }
            if ((e[CPMFILE_OFS_USER]==CPMFILE_USER_FREE)&&(x<entries)) {
                _cpmfile_entry(e,name,x,records,used,old,&cursor);
                x++;
                changed=1;
            }
        }
        if (changed&&(disk_write(sec)!=DISK_OK)) {
            return CPMFILE_ERR_DISK;
        }
    }
    return (disk_sync()==DISK_OK)?CPMFILE_OK:CPMFILE_ERR_DISK;
}

// Makes sure one block is held by a directory entry of its own (no data written).
uint8_t cpmfile_reserve(uint8_t disk, uint8_t user, const char* name, uint16_t block) {
    uint8_t sec[DISK_SECTOR_SIZE];
    disk_select(disk);
    if (disk_status()!=DISK_OK) {
        return CPMFILE_ERR_DISK;
    }

    // pass 1: is it there, does another entry hold the block, a free slot?
    uint16_t free_slot=CPMFILE_ENTRY_COUNT;
    uint8_t found=0;
    for (uint16_t s=0;s<CPMFILE_DIR_SECTORS;s++) {
        _cpmfile_at(s);
        if (disk_read(sec)!=DISK_OK) {
            return CPMFILE_ERR_DISK;
        }
        for (uint8_t k=0;k<CPMFILE_ENTRIES_PER_SECTOR;k++) {
            const uint8_t* e=&sec[k*CPMFILE_ENTRY_SIZE];
            if (e[CPMFILE_OFS_USER]==CPMFILE_USER_FREE) {
                if (free_slot==CPMFILE_ENTRY_COUNT) {
                    free_slot=(uint16_t)(s*CPMFILE_ENTRIES_PER_SECTOR+k);
                }
                continue;
            }
            uint8_t holds=0;
            for (uint8_t j=0;j<CPMFILE_ENTRY_BLOCKS;j++) {
                holds|=(_cpmfile_block(e,j)==block);
            }
            if (holds) {
                if (!_cpmfile_mine(e,user,name)) {
                    return CPMFILE_ERR_FULL;	// any other holder, before or after ours
                }
                found=1;
            }
        }
    }
    if (found) {
        return CPMFILE_OK;
    }
    if (free_slot==CPMFILE_ENTRY_COUNT) {
        return CPMFILE_ERR_DIR;
    }

    // the entry into the first free slot
    _cpmfile_at(free_slot/CPMFILE_ENTRIES_PER_SECTOR);
    if (disk_read(sec)!=DISK_OK) {
        return CPMFILE_ERR_DISK;
    }
    uint8_t* e=&sec[(free_slot%CPMFILE_ENTRIES_PER_SECTOR)*CPMFILE_ENTRY_SIZE];
    memset(e,0,CPMFILE_ENTRY_SIZE);
    e[CPMFILE_OFS_USER]=user;
    memcpy(&e[CPMFILE_OFS_NAME],name,CPMFILE_NAME_LEN);
    e[CPMFILE_OFS_RC]=CPMFILE_BLOCK_RECORDS;
    e[CPMFILE_OFS_AL]=(uint8_t)block;
    e[CPMFILE_OFS_AL+1]=(uint8_t)(block>>8);
    if (disk_write(sec)!=DISK_OK) {
        return CPMFILE_ERR_DISK;
    }
    return (disk_sync()==DISK_OK)?CPMFILE_OK:CPMFILE_ERR_DISK;
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Selects the sector with the linear record number rec.
static void _cpmfile_at(uint16_t rec) {
    disk_track(rec/DISK_SECTORS);
    disk_sector(rec%DISK_SECTORS);
}

// Tells whether an entry belongs to the file (that user, same name).
static uint8_t _cpmfile_mine(const uint8_t* e, uint8_t user, const char* name) {
    if (e[CPMFILE_OFS_USER]!=user) {
        return 0;
    }
    for (uint8_t i=0;i<CPMFILE_NAME_LEN;i++) {
        if ((e[CPMFILE_OFS_NAME+i]&CPMFILE_ATTR_MASK)!=(uint8_t)name[i]) {
            return 0;
        }
    }
    return 1;
}

// Gives block number j of an entry.
static uint16_t _cpmfile_block(const uint8_t* e, uint8_t j) {
    const uint8_t* p=&e[CPMFILE_OFS_AL+CPMFILE_AL_SIZE*j];
    return (uint16_t)(p[0]|(p[1]<<8));
}

// Tells whether a block is set in a bitmap.
static uint8_t _cpmfile_test(const uint8_t* map, uint16_t b) {
    return map[b>>CPMFILE_MAP_SHIFT]&(uint8_t)(1<<(b&CPMFILE_MAP_BIT_MASK));
}

// Sets a block in a bitmap.
static void _cpmfile_set(uint8_t* map, uint16_t b) {
    map[b>>CPMFILE_MAP_SHIFT]|=(uint8_t)(1<<(b&CPMFILE_MAP_BIT_MASK));
}

// Gives the next block for the file: first the blocks no file uses, then the blocks of the old file.
static uint16_t _cpmfile_alloc(const uint8_t* used, const uint8_t* old, uint16_t* cursor) {
    for (;;) {
        uint16_t c=(*cursor)++;
        uint16_t b=(c<CPMFILE_BLOCK_COUNT)?c:(uint16_t)(c-CPMFILE_BLOCK_COUNT);
        if (_cpmfile_test(used,b)) {
            continue;
        }
        // first round: blocks of neither; second round: the old file's
        if ((c<CPMFILE_BLOCK_COUNT)!=(_cpmfile_test(old,b)!=0)) {
            return b;
        }
    }
}

// Builds directory entry x of the file.
static void _cpmfile_entry(uint8_t* e, const char* name, uint16_t x, uint16_t records, const uint8_t* used, const uint8_t* old, uint16_t* cursor) {
    uint16_t r=(uint16_t)(records-x*CPMFILE_ENTRY_RECORDS);
    if (r>CPMFILE_ENTRY_RECORDS) {
        r=CPMFILE_ENTRY_RECORDS;
    }
    memset(e,0,CPMFILE_ENTRY_SIZE);
    e[CPMFILE_OFS_USER]=CPMFILE_USER0;
    memcpy(&e[CPMFILE_OFS_NAME],name,CPMFILE_NAME_LEN);
    // EX/S2 name the last logical extent this entry reaches; RC counts the
    // records in that extent
    uint16_t last=(r==0)?0:(uint16_t)((r-1)/CPMFILE_EXTENT_RECORDS);
    uint16_t ext=(uint16_t)(x*CPMFILE_ENTRY_EXTENTS+last);
    e[CPMFILE_OFS_EX]=(uint8_t)(ext&CPMFILE_EX_MASK);
    e[CPMFILE_OFS_S2]=(uint8_t)(ext>>CPMFILE_S2_SHIFT);
    e[CPMFILE_OFS_RC]=(uint8_t)(r-last*CPMFILE_EXTENT_RECORDS);
    uint16_t n=(uint16_t)((r+CPMFILE_BLOCK_RECORDS-1)/CPMFILE_BLOCK_RECORDS);
    for (uint8_t j=0;j<n;j++) {
        uint16_t b=_cpmfile_alloc(used,old,cursor);
        uint8_t* p=&e[CPMFILE_OFS_AL+CPMFILE_AL_SIZE*j];
        p[0]=(uint8_t)b;
        p[1]=(uint8_t)(b>>8);
    }
}
