// #######################################################################
// ###                                                                 ###
// ###            Host Unit Tests - Disk Layer and Write-Back          ###
// ###                                                                 ###
// #######################################################################
// Runs firmware/src/disk.cpp against a counting fake card. Exit code =
// number of failed checks.
#include "disk.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>
#include <map>
#include <vector>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Fake card ===
#define TEST_START_A            1000		// first block of disk A
#define TEST_START_B            50000		// first block of disk B
#define TEST_BLOCKS_PER_DISK    8192		// 4 MB / 512

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
// the card: lba -> block
static std::map<uint32_t, std::vector<uint8_t> > g_test_card;
static uint32_t g_test_reads;				// block reads
static uint32_t g_test_writes;				// block writes
static uint32_t g_test_last_write;			// lba of the last write
static uint8_t g_test_fail;					// 1 = reads and writes fail

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Block read of the fake card: content = low byte of (lba + offset).
 *
 * @param lba (I) Block.
 * @param buf (O) 512 bytes.
 * @return 1 = ok.
 */
static uint8_t _test_rd(uint32_t lba, uint8_t* buf);

/**
 * Block write of the fake card.
 *
 * @param lba (I) Block.
 * @param buf (I) 512 bytes.
 * @return 1 = ok.
 */
static uint8_t _test_wr(uint32_t lba, uint8_t* buf);

/**
 * Sets up disks A and B (C and D absent) and clears the counters.
 */
static void _test_reset();

/**
 * Selects disk, track and sector.
 *
 * @param d (I) Disk.
 * @param t (I) Track.
 * @param s (I) Sector.
 */
static void _test_at(uint8_t d, uint16_t t, uint16_t s);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Entry point.
int main() {
    uint8_t rec[DISK_SECTOR_SIZE];
    uint8_t pat[DISK_SECTOR_SIZE];

    // mapping: track 0 sector 0 -> first block offset 0
    _test_reset();
    _test_at(0,0,0);
    test_check(disk_read(rec)==DISK_OK&&rec[0]==(uint8_t)TEST_START_A&&rec[127]==(uint8_t)(TEST_START_A+127),"t0 s0: block start+0, offset 0");
    _test_at(0,0,3);
    test_check(disk_read(rec)==DISK_OK&&rec[0]==(uint8_t)(TEST_START_A+384),"t0 s3: same block, offset 384");
    test_check(g_test_reads==1,"t0 s0 and s3: one block read");
    _test_at(0,1023,31);
    uint32_t last=TEST_START_A+TEST_BLOCKS_PER_DISK-1;
    test_check(disk_read(rec)==DISK_OK&&rec[0]==(uint8_t)(last+384),"t1023 s31: last block, offset 384");
    _test_at(1,5,6);
    uint32_t b=TEST_START_B+(5*32+6)/4;
    test_check(disk_read(rec)==DISK_OK&&rec[0]==(uint8_t)(b+256),"disk B t5 s6: block and offset");

    // write-back: four sectors of one block = one SD write at the flush
    _test_reset();
    for (uint16_t s=0;s<4;s++) {
        memset(pat,0x40+s,sizeof(pat));
        _test_at(0,2,(uint16_t)(4+s));
        test_check(disk_write(pat)==DISK_OK,"write sector ok");
    }
    test_check(g_test_writes==0,"no SD write before the flush");
    test_check(g_test_reads==1,"block read once before the first write");
    test_check(disk_sync()==DISK_OK&&g_test_writes==1,"sync: one SD write");
    std::vector<uint8_t>& blk=g_test_card[TEST_START_A+(2*32+4)/4];
    test_check(blk.size()==512&&blk[0]==0x40&&blk[128]==0x41&&blk[384]==0x43&&blk[511]==0x43,"flushed block holds the four sectors");
    test_check(disk_sync()==DISK_OK&&g_test_writes==1,"second sync: nothing to write");

    // switching to another block flushes first
    _test_reset();
    memset(pat,0x55,sizeof(pat));
    _test_at(0,0,0);
    disk_write(pat);
    _test_at(0,0,4);
    test_check(disk_read(rec)==DISK_OK&&g_test_writes==1&&g_test_last_write==TEST_START_A,"other block: dirty one written first");

    // idle flush after DISK_IDLE_MS without access
    _test_reset();
    _test_at(0,0,0);
    disk_write(pat);
    disk_idle(100);
    disk_idle(100+DISK_IDLE_MS-1);
    test_check(g_test_writes==0,"idle: not before DISK_IDLE_MS");
    disk_idle(100+DISK_IDLE_MS);
    test_check(g_test_writes==1,"idle: flushed after DISK_IDLE_MS");
    _test_at(0,0,1);
    disk_write(pat);
    disk_idle(5000);
    disk_idle(5000+DISK_IDLE_MS/2);
    _test_at(0,0,2);
    disk_write(pat);
    disk_idle(5000+DISK_IDLE_MS);
    test_check(g_test_writes==1,"idle: the clock restarts with every access");
    disk_idle(5000+DISK_IDLE_MS+DISK_IDLE_MS);
    test_check(g_test_writes==2,"idle: flushed after the last access");

    // errors
    _test_reset();
    memset(rec,0xAA,sizeof(rec));
    _test_at(2,0,0);
    test_check(disk_read(rec)==DISK_ERR_NODISK&&disk_status()==DISK_ERR_NODISK&&rec[0]==0xAA,"absent disk C: NODISK, no copy");
    _test_at(4,0,0);
    test_check(disk_read(rec)==DISK_ERR_NODISK,"disk 4: NODISK");
    _test_at(0,1024,0);
    test_check(disk_read(rec)==DISK_ERR_RANGE&&rec[0]==0xAA,"track 1024: RANGE");
    _test_at(0,0,32);
    test_check(disk_write(pat)==DISK_ERR_RANGE&&g_test_reads==0,"sector 32: RANGE, nothing read");
    _test_at(0,0,0);
    test_check(disk_read(rec)==DISK_OK&&disk_status()==DISK_OK,"status back to OK");
    g_test_fail=1;
    _test_at(0,9,0);
    test_check(disk_read(rec)==DISK_ERR_SD,"read error: SD");
    g_test_fail=0;
    test_check(disk_read(rec)==DISK_OK,"retry after the error reads the block");

    // a failing write-back keeps the block dirty and is tried again
    _test_reset();
    memset(pat,0x77,sizeof(pat));
    _test_at(0,3,0);
    disk_write(pat);
    g_test_fail=1;
    test_check(disk_sync()==DISK_ERR_SD&&g_test_writes==0,"sync fails: SD error, nothing written");
    _test_at(0,3,4);
    test_check(disk_read(rec)==DISK_ERR_SD,"other block while the write-back fails: SD error");
    disk_idle(10000);
    disk_idle(10000+DISK_IDLE_MS);
    test_check(g_test_writes==0,"idle flush fails too");
    g_test_fail=0;
    disk_idle(10000+2*DISK_IDLE_MS);
    test_check(g_test_writes==1&&g_test_card[TEST_START_A+3*32/4][0]==0x77,"idle retries one period later and writes the block");

    // a lasting write-back failure is dropped after a few tries: later
    // accesses work again (the NOR flash refuses some writes for good)
    _test_reset();
    memset(pat,0x66,sizeof(pat));
    _test_at(0,5,0);
    disk_write(pat);
    g_test_fail=1;
    int tries=0;
    while ((disk_sync()==DISK_ERR_SD)&&(tries<100)) {
        tries++;
        g_test_fail=1;
    }
    test_check(tries==4,"write-back dropped after 4 failed tries");
    g_test_fail=0;
    _test_at(0,6,0);
    test_check(disk_read(rec)==DISK_OK,"after the drop: reads work again");
    test_check(disk_sync()==DISK_OK&&g_test_writes==0,"after the drop: nothing left to write");

    // select sets the status: absent disk -> NODISK, present -> OK
    _test_reset();
    disk_select(2);
    test_check(disk_status()==DISK_ERR_NODISK,"select absent C: status NODISK");
    disk_select(DISK_COUNT+5);
    test_check(disk_status()==DISK_ERR_NODISK,"select a disk past D:: status NODISK");
    disk_select(1);
    test_check(disk_status()==DISK_OK,"select B: status OK");

    // getters
    _test_at(1,700,17);
    test_check(disk_get_disk()==1&&disk_get_track()==700&&disk_get_sector()==17,"getters");

    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Block read of the fake card: content = low byte of (lba + offset).
static uint8_t _test_rd(uint32_t lba, uint8_t* buf) {
    if (g_test_fail) {
        return 0;
    }
    g_test_reads++;
    std::map<uint32_t, std::vector<uint8_t> >::iterator it=g_test_card.find(lba);
    if (it!=g_test_card.end()) {
        memcpy(buf,&it->second[0],512);
    } else {
        for (uint16_t i=0;i<512;i++) {
            buf[i]=(uint8_t)(lba+i);
        }
    }
    return 1;
}

// Block write of the fake card.
static uint8_t _test_wr(uint32_t lba, uint8_t* buf) {
    if (g_test_fail) {
        return 0;
    }
    g_test_writes++;
    g_test_last_write=lba;
    g_test_card[lba].assign(buf,buf+512);
    return 1;
}

// Sets up disks A and B (C and D absent) and clears the counters.
static void _test_reset() {
    static const uint32_t start[DISK_COUNT]={TEST_START_A,TEST_START_B,0,0};
    g_test_card.clear();
    disk_init(_test_rd,_test_wr,start);
    g_test_reads=0;
    g_test_writes=0;
    g_test_last_write=0;
    g_test_fail=0;
}

// Selects disk, track and sector.
static void _test_at(uint8_t d, uint16_t t, uint16_t s) {
    disk_select(d);
    disk_track(t);
    disk_sector(s);
}
