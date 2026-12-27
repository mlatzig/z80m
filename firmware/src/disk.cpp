// #######################################################################
// ###                                                                 ###
// ###             CP/M Disks A:-D: on the SD Card Images              ###
// ###                                                                 ###
// #######################################################################
#include "disk.h"

#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Buffer ===
// the buffer holds no block
#define DISK_NO_BLOCK           0xFFFFFFFFUL
// CP/M sectors per SD block
#define DISK_SECTORS_PER_BLOCK  (DISK_BLOCK_SIZE/DISK_SECTOR_SIZE)
// === Write-back failures ===
// a block whose write-back failed this often is dropped (reported as an
// error): a short card hiccup is retried, a lasting refusal (NOR flash:
// the spare sector, locked copies) must not stop every later access
#define DISK_WB_TRIES           4

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static disk_blk_t g_disk_rd;				// block read hook
static disk_blk_t g_disk_wr;				// block write hook
static uint32_t g_disk_start[DISK_COUNT];	// first block per image, 0 = none
static uint8_t g_disk_buf[DISK_BLOCK_SIZE];	// the one block buffer
static uint32_t g_disk_lba;					// block in the buffer
static uint8_t g_disk_dirty;				// buffer changed since read
static uint8_t g_disk_wb_fails;				// failed write-backs of the dirty block
static uint8_t g_disk_touched;				// access since the last disk_idle()
static uint32_t g_disk_last_ms;				// time of the last access seen
static uint8_t g_disk_sel;					// selected disk
static uint16_t g_disk_trk;					// selected track
static uint16_t g_disk_sec;					// selected sector
static uint8_t g_disk_status;				// status of the last operation

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Finds the block and offset of the selected sector.
 *
 * @param lba (O) Block.
 * @param ofs (O) Byte offset in the block.
 * @return DISK_OK, DISK_ERR_NODISK or DISK_ERR_RANGE.
 */
static uint8_t _disk_locate(uint32_t* lba, uint16_t* ofs);

/**
 * Writes the dirty buffer back; drops it after DISK_WB_TRIES failures.
 *
 * @return DISK_OK (written or not dirty) or DISK_ERR_SD (failed, maybe dropped).
 */
static uint8_t _disk_writeback();

/**
 * Brings a block into the buffer, writing a dirty one back first.
 *
 * @param lba (I) Block.
 * @return DISK_OK or DISK_ERR_SD.
 */
static uint8_t _disk_load(uint32_t lba);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Sets the block hooks and the image start blocks, empties the buffer.
void disk_init(disk_blk_t rd, disk_blk_t wr, const uint32_t* start) {
    g_disk_rd=rd;
    g_disk_wr=wr;
    for (uint8_t i=0;i<DISK_COUNT;i++) {
        g_disk_start[i]=start[i];
    }
    g_disk_lba=DISK_NO_BLOCK;
    g_disk_dirty=0;
    g_disk_wb_fails=0;
    g_disk_touched=0;
    g_disk_last_ms=0;
    g_disk_sel=0;
    g_disk_trk=0;
    g_disk_sec=0;
    g_disk_status=DISK_OK;
}

// Gives the 512-byte block buffer (fat_find() uses it once at boot, before disk_init()).
uint8_t* disk_buffer() {
    return g_disk_buf;
}

// Selects the disk and sets the status (DISK_ERR_NODISK without an image).
void disk_select(uint8_t d) {
    g_disk_sel=d;
    g_disk_status=((d<DISK_COUNT)&&(g_disk_start[d]!=0))?DISK_OK:DISK_ERR_NODISK;
}

// Gives the selected disk.
uint8_t disk_get_disk() {
    return g_disk_sel;
}

// Sets the track.
void disk_track(uint16_t t) {
    g_disk_trk=t;
}

// Gives the track.
uint16_t disk_get_track() {
    return g_disk_trk;
}

// Sets the sector.
void disk_sector(uint16_t s) {
    g_disk_sec=s;
}

// Gives the sector.
uint16_t disk_get_sector() {
    return g_disk_sec;
}

// Reads the selected sector.
uint8_t disk_read(uint8_t* dst) {
    uint32_t lba;
    uint16_t ofs;
    g_disk_touched=1;
    g_disk_status=_disk_locate(&lba,&ofs);
    if (g_disk_status==DISK_OK) {
        g_disk_status=_disk_load(lba);
    }
    if (g_disk_status==DISK_OK) {
        memcpy(dst,&g_disk_buf[ofs],DISK_SECTOR_SIZE);
    }
    return g_disk_status;
}

// Writes the selected sector (into the buffer; the card follows later).
uint8_t disk_write(const uint8_t* src) {
    uint32_t lba;
    uint16_t ofs;
    g_disk_touched=1;
    g_disk_status=_disk_locate(&lba,&ofs);
    if (g_disk_status==DISK_OK) {
        g_disk_status=_disk_load(lba);
    }
    if (g_disk_status==DISK_OK) {
        memcpy(&g_disk_buf[ofs],src,DISK_SECTOR_SIZE);
        g_disk_dirty=1;
    }
    return g_disk_status;
}

// Writes the buffer back to the card if it is dirty.
uint8_t disk_sync() {
    g_disk_status=_disk_writeback();
    return g_disk_status;
}

// Flushes the buffer after DISK_IDLE_MS without disk access; call it often.
void disk_idle(uint32_t now_ms) {
    if (g_disk_touched) {
        g_disk_touched=0;
        g_disk_last_ms=now_ms;
        return;
    }
    if (g_disk_dirty&&((now_ms-g_disk_last_ms)>=DISK_IDLE_MS)) {
        if (_disk_writeback()!=DISK_OK) {
            // try again one period later (until it is dropped)
            g_disk_last_ms=now_ms;
        }
    }
}

// Gives the status of the last operation.
uint8_t disk_status() {
    return g_disk_status;
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Finds the block and offset of the selected sector.
static uint8_t _disk_locate(uint32_t* lba, uint16_t* ofs) {
    if ((g_disk_sel>=DISK_COUNT)||(g_disk_start[g_disk_sel]==0)) {
        return DISK_ERR_NODISK;
    }
    if ((g_disk_trk>=DISK_TRACKS)||(g_disk_sec>=DISK_SECTORS)) {
        return DISK_ERR_RANGE;
    }
    uint32_t n=(uint32_t)g_disk_trk*DISK_SECTORS+g_disk_sec;
    *lba=g_disk_start[g_disk_sel]+n/DISK_SECTORS_PER_BLOCK;
    *ofs=(uint16_t)((n%DISK_SECTORS_PER_BLOCK)*DISK_SECTOR_SIZE);
    return DISK_OK;
}

// Writes the dirty buffer back; drops it after DISK_WB_TRIES failures.
static uint8_t _disk_writeback() {
    if (!g_disk_dirty) {
        return DISK_OK;
    }
    if (g_disk_wr(g_disk_lba,g_disk_buf)) {
        g_disk_dirty=0;
        g_disk_wb_fails=0;
        return DISK_OK;
    }
    if (++g_disk_wb_fails>=DISK_WB_TRIES) {
        g_disk_dirty=0;						// dropped: this access reports it
        g_disk_wb_fails=0;
        g_disk_lba=DISK_NO_BLOCK;
    }
    return DISK_ERR_SD;
}

// Brings a block into the buffer, writing a dirty one back first.
static uint8_t _disk_load(uint32_t lba) {
    if (lba==g_disk_lba) {
        return DISK_OK;
    }
    if (g_disk_dirty&&(_disk_writeback()!=DISK_OK)) {
        return DISK_ERR_SD;
    }
    g_disk_lba=DISK_NO_BLOCK;
    if (!g_disk_rd(lba,g_disk_buf)) {
        return DISK_ERR_SD;
    }
    g_disk_lba=lba;
    return DISK_OK;
}
