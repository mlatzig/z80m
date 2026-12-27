// #######################################################################
// ###                                                                 ###
// ###            Host Unit Tests - One File onto a CP/M Disk          ###
// ###                                                                 ###
// #######################################################################
// Runs firmware/src/cpmfile.cpp through disk.cpp on a 4 MB image in RAM.
// The final image goes to <argv[1]>/cf.dsk with the expected file contents
// beside it (cf_*.bin); the Makefile reads them back with tools/cpmput.
// Exit code = number of failed checks.
#include "cpmfile.h"
#include "disk.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>
#include <string>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Fake card ===
#define TEST_START_A            100			// first block of disk A
#define TEST_BLOCK_SIZE         (CPMFILE_BLOCK_RECORDS*DISK_SECTOR_SIZE)	// 4 KB
#define TEST_IMAGE_BYTES        ((long)CPMFILE_BLOCK_COUNT*TEST_BLOCK_SIZE)	// 4 MB
#define TEST_USER1              1			// user of the filler entries

// === Files ===
#define TEST_XR_SIZE            700			// 6 records, last one partial
#define TEST_BIG_SIZE           40000		// 313 records, two entries
#define TEST_SMALL_SIZE         9000		// 71 records, 3 blocks
#define TEST_XS_SIZE            40000		// 313 records
#define TEST_NAME_BIG           "BIG     BIN"
#define TEST_NAME_XR            "XR      COM"
#define TEST_NAME_XS            "XS      COM"
#define TEST_NAME_Z0            "Z0      BIN"
#define TEST_NAME_SPARE         "$SPARE  SYS"
#define TEST_USER_SPARE         0x1F		// user of the reserved entry

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_test_img[TEST_IMAGE_BYTES];	// disk A
static uint8_t g_test_snap[TEST_IMAGE_BYTES];	// copy to see "unchanged"
static uint8_t g_test_fail;					// 1 = the card fails
static uint8_t g_test_xr[TEST_XR_SIZE];
static uint8_t g_test_big[TEST_BIG_SIZE];
static uint8_t g_test_xs[TEST_XS_SIZE];
static uint8_t g_test_before[CPMFILE_BLOCK_COUNT];	// blocks of a file before a replace
static uint8_t g_test_after[CPMFILE_BLOCK_COUNT];	// and after it

/************************************************************************/
/* Data                                                                 */
/************************************************************************/
// image start blocks: disk A only
static const uint32_t TEST_START[DISK_COUNT]={TEST_START_A,0,0,0};

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Block read of the fake card.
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
 * Copy hook (the firmware passes memcpy_P).
 *
 * @param dst (O) Destination.
 * @param src (I) Source.
 * @param n (I) Bytes.
 */
static void _test_copy(uint8_t* dst, const uint8_t* src, uint8_t n);

/**
 * Fresh image (all E5), disk A only.
 */
static void _test_fresh();

/**
 * Gives directory entry i of the image.
 *
 * @param i (I) Entry.
 * @return The CPMFILE_ENTRY_SIZE bytes.
 */
static uint8_t* _test_entry(int i);

/**
 * Gives block number j of an entry.
 *
 * @param e (I) Entry.
 * @param j (I) 0..CPMFILE_ENTRY_BLOCKS-1.
 * @return Block (0 = none).
 */
static int _test_block(const uint8_t* e, int j);

/**
 * Tells whether an entry is a used one of the name (user 0, attributes ignored).
 *
 * @param e (I) Entry.
 * @param name (I) CPMFILE_NAME_LEN bytes.
 * @return 1 if it is.
 */
static int _test_is(const uint8_t* e, const char* name);

/**
 * Counts the used directory entries of a name.
 *
 * @param name (I) CPMFILE_NAME_LEN bytes.
 * @return Entries.
 */
static int _test_entries(const char* name);

/**
 * Counts the blocks named by used directory entries.
 *
 * @return Blocks.
 */
static int _test_used_blocks();

/**
 * Marks the blocks of a file in a table.
 *
 * @param name (I) CPMFILE_NAME_LEN bytes.
 * @param mark (O) CPMFILE_BLOCK_COUNT flags, set for the file's blocks.
 */
static void _test_blocks_of(const char* name, uint8_t* mark);

/**
 * Blocks a file of size bytes takes.
 *
 * @param size (I) Bytes.
 * @return Blocks.
 */
static int _test_blocks_for(long size);

/**
 * Fills directory entries 0..n-1 with user-1 files.
 *
 * @param n (I) Entries.
 * @param first (I) First block to give them, 0 = no blocks.
 * @param last (I) Blocks are given up to below last.
 */
static void _test_fill(int n, int first, int last);

/**
 * Writes a file of the host.
 *
 * @param path (I) File.
 * @param data (I) Contents.
 * @param size (I) Bytes.
 * @return 1 = ok.
 */
static int _test_save(const std::string& path, const uint8_t* data, long size);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Entry point.
int main(int argc, char** argv) {
    std::string dir=(argc>1)?argv[1]:".";
    for (int i=0;i<TEST_XR_SIZE;i++) {
        g_test_xr[i]=(uint8_t)(i*7+1);
    }
    for (int i=0;i<TEST_BIG_SIZE;i++) {
        g_test_big[i]=(uint8_t)(i%251);
        g_test_xs[i]=(uint8_t)(255-i%253);
    }
    int big=_test_blocks_for(TEST_BIG_SIZE);
    int small=_test_blocks_for(TEST_SMALL_SIZE);
    int xr=_test_blocks_for(TEST_XR_SIZE);
    int xs=_test_blocks_for(TEST_XS_SIZE);

    // put, replace (attribute bit set on the old one)
    _test_fresh();
    test_check(cpmfile_put(0,TEST_NAME_BIG,g_test_big,TEST_BIG_SIZE,_test_copy)==CPMFILE_OK,"put 40000 bytes");
    test_check(_test_entries(TEST_NAME_BIG)==2,"40000 bytes take two entries");
    test_check(_test_used_blocks()==big,"40000 bytes take their blocks");
    test_check(cpmfile_put(0,TEST_NAME_XR,g_test_xr,TEST_XR_SIZE,_test_copy)==CPMFILE_OK,"put 700 bytes");
    for (int i=0;i<CPMFILE_ENTRY_COUNT;i++) {
        if (_test_is(_test_entry(i),TEST_NAME_BIG)) {
            _test_entry(i)[CPMFILE_OFS_TYPE]|=CPMFILE_ATTR_BIT;	// R/O
        }
    }
    _test_blocks_of(TEST_NAME_BIG,g_test_before);
    test_check(cpmfile_put(0,TEST_NAME_BIG,g_test_big,TEST_SMALL_SIZE,_test_copy)==CPMFILE_OK,"replace with 9000 bytes");
    test_check(_test_entries(TEST_NAME_BIG)==1,"replaced file has one entry");
    test_check(_test_used_blocks()==xr+small,"old blocks freed");
    _test_blocks_of(TEST_NAME_BIG,g_test_after);
    int shared=0;
    for (int b=0;b<CPMFILE_BLOCK_COUNT;b++) {
        shared+=g_test_before[b]&&g_test_after[b];
    }
    test_check(shared==0,"replace writes into blocks the old file did not use");
    test_check(cpmfile_put(0,TEST_NAME_XS,g_test_xs,TEST_XS_SIZE,_test_copy)==CPMFILE_OK,"put XS after the replace");
    test_check(cpmfile_put(0,TEST_NAME_Z0,g_test_xs,0,_test_copy)==CPMFILE_OK,"put 0 bytes");
    test_check(_test_entries(TEST_NAME_Z0)==1,"0 bytes take one entry");
    test_check(_test_used_blocks()==xr+small+xs,"0 bytes take no block");
    int ok=_test_save(dir+"/cf.dsk",g_test_img,TEST_IMAGE_BYTES);
    ok&=_test_save(dir+"/cf_xr.bin",g_test_xr,TEST_XR_SIZE);
    ok&=_test_save(dir+"/cf_big.bin",g_test_big,TEST_SMALL_SIZE);
    ok&=_test_save(dir+"/cf_xs.bin",g_test_xs,TEST_XS_SIZE);
    test_check(ok,"image and inputs saved");

    // directory full: nothing changes
    _test_fresh();
    _test_fill(CPMFILE_ENTRY_COUNT-1,0,0);
    memcpy(g_test_snap,g_test_img,TEST_IMAGE_BYTES);
    test_check(cpmfile_put(0,TEST_NAME_XS,g_test_xs,TEST_XS_SIZE,_test_copy)==CPMFILE_ERR_DIR,"two entries into one free: refused");
    test_check(memcmp(g_test_snap,g_test_img,TEST_IMAGE_BYTES)==0,"directory full: image unchanged");
    test_check(cpmfile_put(0,TEST_NAME_XR,g_test_xr,TEST_XR_SIZE,_test_copy)==CPMFILE_OK,"one entry into the last free one");

    // disk full: all blocks but one held by user-1 entries
    _test_fresh();
    _test_fill((CPMFILE_BLOCK_COUNT-1-CPMFILE_DIR_BLOCK_COUNT+CPMFILE_ENTRY_BLOCKS-1)/CPMFILE_ENTRY_BLOCKS,CPMFILE_DIR_BLOCK_COUNT,CPMFILE_BLOCK_COUNT-1);
    memcpy(g_test_snap,g_test_img,TEST_IMAGE_BYTES);
    test_check(cpmfile_put(0,TEST_NAME_XS,g_test_xs,2*TEST_BLOCK_SIZE,_test_copy)==CPMFILE_ERR_FULL,"two blocks into one free: refused");
    test_check(memcmp(g_test_snap,g_test_img,TEST_IMAGE_BYTES)==0,"disk full: image unchanged");
    test_check(cpmfile_put(0,TEST_NAME_XS,g_test_xs,TEST_BLOCK_SIZE,_test_copy)==CPMFILE_OK,"one block into the last free one");
    test_check(memcmp(&g_test_img[(long)(CPMFILE_BLOCK_COUNT-1)*TEST_BLOCK_SIZE],g_test_xs,TEST_BLOCK_SIZE)==0,"data in the last block");
    // the disk is full now: a replace may only use the old file's block
    test_check(cpmfile_put(0,TEST_NAME_XS,g_test_xr,TEST_XR_SIZE,_test_copy)==CPMFILE_OK,"full disk: replace into the old file's block");
    test_check(memcmp(&g_test_img[(long)(CPMFILE_BLOCK_COUNT-1)*TEST_BLOCK_SIZE],g_test_xr,TEST_XR_SIZE)==0,"new data in the old file's block");
    test_check(_test_entries(TEST_NAME_XS)==1,"full disk: one entry after the replace");

    // reserve one block (the NOR flash spare on D:): written once, kept, refused
    _test_fresh();
    int last=CPMFILE_BLOCK_COUNT-1;
    test_check(cpmfile_reserve(0,TEST_USER_SPARE,TEST_NAME_SPARE,(uint16_t)last)==CPMFILE_OK,"reserve on a fresh disk");
    test_check(_test_entry(0)[CPMFILE_OFS_USER]==TEST_USER_SPARE&&_test_block(_test_entry(0),0)==last&&_test_entry(0)[CPMFILE_OFS_RC]==CPMFILE_BLOCK_RECORDS,"reserve: user, block, RC");
    test_check(cpmfile_reserve(0,TEST_USER_SPARE,TEST_NAME_SPARE,(uint16_t)last)==CPMFILE_OK&&_test_entry(1)[CPMFILE_OFS_USER]==CPMFILE_USER_FREE,"reserve again: kept, no second entry");
    test_check(cpmfile_put(0,TEST_NAME_XR,g_test_xr,TEST_XR_SIZE,_test_copy)==CPMFILE_OK,"put beside the reserved block");
    _test_fresh();
    _test_fill((CPMFILE_BLOCK_COUNT-1-CPMFILE_DIR_BLOCK_COUNT+CPMFILE_ENTRY_BLOCKS-1)/CPMFILE_ENTRY_BLOCKS,CPMFILE_DIR_BLOCK_COUNT,CPMFILE_BLOCK_COUNT-1);
    test_check(cpmfile_reserve(0,TEST_USER_SPARE,TEST_NAME_SPARE,(uint16_t)last)==CPMFILE_OK,"reserve the only free block");
    test_check(cpmfile_put(0,TEST_NAME_XS,g_test_xs,TEST_BLOCK_SIZE,_test_copy)==CPMFILE_ERR_FULL,"a file never gets the reserved block");
    _test_fresh();
    _test_fill(1,last,last+1);
    memcpy(g_test_snap,g_test_img,TEST_IMAGE_BYTES);
    test_check(cpmfile_reserve(0,TEST_USER_SPARE,TEST_NAME_SPARE,(uint16_t)last)==CPMFILE_ERR_FULL,"reserve: block held by a file refused");
    test_check(memcmp(g_test_snap,g_test_img,TEST_IMAGE_BYTES)==0,"reserve refused: image unchanged");
    _test_fresh();
    _test_fill(CPMFILE_ENTRY_COUNT,0,0);
    test_check(cpmfile_reserve(0,TEST_USER_SPARE,TEST_NAME_SPARE,(uint16_t)last)==CPMFILE_ERR_DIR,"reserve: directory full");
    _test_fresh();
    test_check(cpmfile_reserve(0,TEST_USER_SPARE,TEST_NAME_SPARE,(uint16_t)last)==CPMFILE_OK,"reserve, then a cross-linked file");
    {
        uint8_t* e=_test_entry(1);			// entry 0 is ours; a user-0 file behind it claims the block too
        memset(e,0,CPMFILE_ENTRY_SIZE);
        e[CPMFILE_OFS_USER]=CPMFILE_USER0;
        memcpy(&e[CPMFILE_OFS_NAME],TEST_NAME_BIG,CPMFILE_NAME_LEN);
        e[CPMFILE_OFS_AL]=(uint8_t)last;
        e[CPMFILE_OFS_AL+1]=(uint8_t)(last>>8);
    }
    disk_init(_test_rd,_test_wr,TEST_START);	// drop the cached directory block
    test_check(cpmfile_reserve(0,TEST_USER_SPARE,TEST_NAME_SPARE,(uint16_t)last)==CPMFILE_ERR_FULL,"reserve: a file after ours holds the block too");

    // card error, absent disk
    _test_fresh();
    g_test_fail=1;
    test_check(cpmfile_put(0,TEST_NAME_XR,g_test_xr,TEST_XR_SIZE,_test_copy)==CPMFILE_ERR_DISK,"card error");
    g_test_fail=0;
    test_check(cpmfile_put(1,TEST_NAME_XR,g_test_xr,TEST_XR_SIZE,_test_copy)==CPMFILE_ERR_DISK,"absent disk B");
    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Block read of the fake card.
static uint8_t _test_rd(uint32_t lba, uint8_t* buf) {
    if (g_test_fail) {
        return 0;
    }
    memcpy(buf,&g_test_img[(long)(lba-TEST_START_A)*DISK_BLOCK_SIZE],DISK_BLOCK_SIZE);
    return 1;
}

// Block write of the fake card.
static uint8_t _test_wr(uint32_t lba, uint8_t* buf) {
    if (g_test_fail) {
        return 0;
    }
    memcpy(&g_test_img[(long)(lba-TEST_START_A)*DISK_BLOCK_SIZE],buf,DISK_BLOCK_SIZE);
    return 1;
}

// Copy hook (the firmware passes memcpy_P).
static void _test_copy(uint8_t* dst, const uint8_t* src, uint8_t n) {
    memcpy(dst,src,n);
}

// Fresh image (all E5), disk A only.
static void _test_fresh() {
    memset(g_test_img,CPMFILE_USER_FREE,TEST_IMAGE_BYTES);
    disk_init(_test_rd,_test_wr,TEST_START);
}

// Gives directory entry i of the image.
static uint8_t* _test_entry(int i) {
    return &g_test_img[i*CPMFILE_ENTRY_SIZE];
}

// Gives block number j of an entry.
static int _test_block(const uint8_t* e, int j) {
    const uint8_t* p=&e[CPMFILE_OFS_AL+CPMFILE_AL_SIZE*j];
    return p[0]|(p[1]<<8);
}

// Tells whether an entry is a used one of the name (user 0, attributes ignored).
static int _test_is(const uint8_t* e, const char* name) {
    if (e[CPMFILE_OFS_USER]!=CPMFILE_USER0) {
        return 0;
    }
    for (int k=0;k<CPMFILE_NAME_LEN;k++) {
        if ((e[CPMFILE_OFS_NAME+k]&~CPMFILE_ATTR_BIT)!=(uint8_t)name[k]) {
            return 0;
        }
    }
    return 1;
}

// Counts the used directory entries of a name.
static int _test_entries(const char* name) {
    int n=0;
    for (int i=0;i<CPMFILE_ENTRY_COUNT;i++) {
        n+=_test_is(_test_entry(i),name);
    }
    return n;
}

// Counts the blocks named by used directory entries.
static int _test_used_blocks() {
    int n=0;
    for (int i=0;i<CPMFILE_ENTRY_COUNT;i++) {
        const uint8_t* e=_test_entry(i);
        if (e[CPMFILE_OFS_USER]==CPMFILE_USER_FREE) {
            continue;
        }
        for (int j=0;j<CPMFILE_ENTRY_BLOCKS;j++) {
            n+=(_test_block(e,j)!=0);
        }
    }
    return n;
}

// Marks the blocks of a file in a table.
static void _test_blocks_of(const char* name, uint8_t* mark) {
    memset(mark,0,CPMFILE_BLOCK_COUNT);
    for (int i=0;i<CPMFILE_ENTRY_COUNT;i++) {
        const uint8_t* e=_test_entry(i);
        if (!_test_is(e,name)) {
            continue;
        }
        for (int j=0;j<CPMFILE_ENTRY_BLOCKS;j++) {
            mark[_test_block(e,j)]=(_test_block(e,j)!=0);
        }
    }
}

// Blocks a file of size bytes takes.
static int _test_blocks_for(long size) {
    return (int)((size+TEST_BLOCK_SIZE-1)/TEST_BLOCK_SIZE);
}

// Fills directory entries 0..n-1 with user-1 files.
static void _test_fill(int n, int first, int last) {
    int b=first;
    for (int i=0;i<n;i++) {
        uint8_t* e=_test_entry(i);
        memset(e,0,CPMFILE_ENTRY_SIZE);
        e[CPMFILE_OFS_USER]=TEST_USER1;
        char name[CPMFILE_NAME_LEN+1];
        snprintf(name,sizeof(name),"F%07d   ",i%10000000);
        memcpy(&e[CPMFILE_OFS_NAME],name,CPMFILE_NAME_LEN);
        for (int j=0;(j<CPMFILE_ENTRY_BLOCKS)&&(first>0)&&(b<last);j++,b++) {
            uint8_t* p=&e[CPMFILE_OFS_AL+CPMFILE_AL_SIZE*j];
            p[0]=(uint8_t)b;
            p[1]=(uint8_t)(b>>8);
        }
    }
}

// Writes a file of the host.
static int _test_save(const std::string& path, const uint8_t* data, long size) {
    FILE* f=fopen(path.c_str(),"wb");
    if (!f) {
        return 0;
    }
    long n=(long)fwrite(data,1,(size_t)size,f);
    return (fclose(f)==0)&&(n==size);
}
