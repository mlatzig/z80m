// #######################################################################
// ###                                                                 ###
// ###              Host Unit Tests - FAT32 Image Discovery            ###
// ###                                                                 ###
// #######################################################################
// Runs firmware/src/fat.cpp against card images built in memory: MBR or
// superfloppy, FAT32 boot sector, FAT, root directory. Exit code = number
// of failed checks.
#include "fat.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>
#include <map>
#include <vector>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Card layout of the builder ===
#define TEST_PART_LBA           2048		// partition start (MBR case)
#define TEST_SPC_DEFAULT        8			// sectors per cluster (4 KB)
#define TEST_RESERVED           32			// reserved sectors
#define TEST_FAT_SECTORS        64			// sectors per FAT
#define TEST_IMG_FIRST          10			// first cluster of image A
// end of chain
#define TEST_EOC                0x0FFFFFFFUL

// === Directory entries ===
#define TEST_ATTR_FILE          0x20		// archive bit: a plain file
#define TEST_ATTR_DIR           0x10		// a directory
#define TEST_ATTR_LFN           0x0F		// long file name part
#define TEST_DELETED            0xE5		// first name byte of a deleted entry

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
// the card: lba -> block
static std::map<uint32_t, std::vector<uint8_t> > g_test_card;
static uint8_t g_test_spc=TEST_SPC_DEFAULT;	// sectors per cluster of the next card
static uint32_t g_test_img_clusters;		// clusters per image on the current card
static uint8_t g_test_slot;					// MBR slot of the FAT32 partition
static uint8_t g_test_type=0x0C;			// its partition type
static uint32_t g_test_part;				// partition start of the current card
static uint8_t g_test_fail_reads;			// 1 = every read fails

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Block read of the simulated card.
 *
 * @param lba (I) Block.
 * @param buf (O) 512 bytes.
 * @return 1 = ok.
 */
static uint8_t _test_read(uint32_t lba, uint8_t* buf);

/**
 * Gives a writable block of the simulated card (created as zeros).
 *
 * @param lba (I) Block.
 * @return The 512 bytes.
 */
static uint8_t* _test_block(uint32_t lba);

/**
 * Puts a 32-bit little-endian value into a block.
 *
 * @param p (O) Target.
 * @param v (I) Value.
 */
static void _test_put32(uint8_t* p, uint32_t v);

/**
 * Builds an empty FAT32 card: MBR (or superfloppy), boot sector, root
 * directory in cluster 2.
 *
 * @param superfloppy (I) 1 = no MBR, the boot sector is block 0.
 */
static void _test_card(uint8_t superfloppy);

/**
 * Sets one FAT entry.
 *
 * @param cluster (I) Cluster.
 * @param value (I) Next cluster or TEST_EOC.
 */
static void _test_fat(uint32_t cluster, uint32_t value);

/**
 * First block of a cluster.
 *
 * @param cluster (I) Cluster.
 * @return LBA.
 */
static uint32_t _test_lba(uint32_t cluster);

/**
 * Writes a directory entry into the root directory.
 *
 * @param slot (I) Entry number (16 per block, 128 per cluster).
 * @param name (I) 11 characters, 8.3 without dot.
 * @param attr (I) Attribute byte.
 * @param cluster (I) First cluster.
 * @param size (I) File size.
 */
static void _test_dirent(uint16_t slot, const char* name, uint8_t attr, uint32_t cluster, uint32_t size);

/**
 * Adds an image with a contiguous chain.
 *
 * @param slot (I) Directory slot.
 * @param letter (I) 'A'..'D'.
 * @param first (I) First cluster.
 */
static void _test_image(uint16_t slot, char letter, uint32_t first);

/**
 * Runs fat_find on the current card.
 *
 * @param start (O) Start LBAs.
 * @param state (O) States.
 * @return Result of fat_find.
 */
static uint8_t _test_find(uint32_t* start, uint8_t* state);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Entry point.
int main() {
    uint32_t start[FAT_IMAGES];
    uint8_t state[FAT_IMAGES];
    uint8_t r;

    // all four, MBR
    _test_card(0);
    for (uint8_t i=0;i<FAT_IMAGES;i++) {
        _test_image((uint16_t)i,(char)('A'+i),TEST_IMG_FIRST+i*g_test_img_clusters);
    }
    r=_test_find(start,state);
    test_check(r==FAT_OK,"mbr: FAT_OK");
    uint8_t all=1;
    for (uint8_t i=0;i<FAT_IMAGES;i++) {
        all&=(state[i]==FAT_IMG_OK)&&(start[i]==_test_lba(TEST_IMG_FIRST+i*g_test_img_clusters));
    }
    test_check(all,"mbr: four images, right start blocks");

    // superfloppy
    _test_card(1);
    _test_image(0,'A',TEST_IMG_FIRST);
    r=_test_find(start,state);
    test_check(r==FAT_OK&&state[0]==FAT_IMG_OK&&start[0]==_test_lba(TEST_IMG_FIRST),"superfloppy: image A found");
    test_check(state[1]==FAT_IMG_MISSING&&state[3]==FAT_IMG_MISSING,"superfloppy: B-D missing");

    // wrong size, fragmented, skipped entries
    _test_card(0);
    _test_dirent(0,"CPMA    DSK",TEST_ATTR_FILE,TEST_IMG_FIRST,FAT_IMAGE_BYTES-128);
    for (uint32_t c=0;c<g_test_img_clusters;c++) {
        _test_fat(TEST_IMG_FIRST+c,(c+1<g_test_img_clusters)?TEST_IMG_FIRST+c+1:TEST_EOC);
    }
    uint32_t fb=TEST_IMG_FIRST+g_test_img_clusters;
    _test_dirent(1,"CPMB    DSK",TEST_ATTR_FILE,fb,FAT_IMAGE_BYTES);
    for (uint32_t c=0;c<g_test_img_clusters;c++) {
        uint32_t cl=fb+c+(c>=500?1:0);		// a gap after 500 clusters
        uint32_t nx=fb+c+1+((c+1)>=500?1:0);
        _test_fat(cl,(c+1<g_test_img_clusters)?nx:TEST_EOC);
    }
    uint8_t* d=_test_block(_test_lba(2));
    _test_dirent(2,"CPMC    DSK",TEST_ATTR_FILE,fb+2000,FAT_IMAGE_BYTES);
    d[2*32]=TEST_DELETED;					// deleted entry for C
    _test_dirent(3,"AB      CDE",TEST_ATTR_LFN,0,0);	// LFN fragment
    _test_dirent(4,"CPMD    DSK",TEST_ATTR_DIR,fb+3000,0);	// a directory, not a file
    r=_test_find(start,state);
    test_check(r==FAT_OK,"mixed: FAT_OK");
    test_check(state[0]==FAT_IMG_SIZE,"mixed: A wrong size");
    test_check(state[1]==FAT_IMG_FRAGMENTED,"mixed: B fragmented");
    test_check(state[2]==FAT_IMG_MISSING,"mixed: deleted C is missing");
    test_check(state[3]==FAT_IMG_MISSING,"mixed: directory D is missing");

    // lower case 8.3 name does not match; image in the second root cluster
    _test_card(0);
    _test_fat(2,3);
    _test_fat(3,TEST_EOC);
    _test_dirent(0,"cpma    dsk",TEST_ATTR_FILE,TEST_IMG_FIRST,FAT_IMAGE_BYTES);
    for (uint16_t s=1;s<128;s++) {
        _test_dirent(s,"DELETED TXT",TEST_ATTR_FILE,0,0);
        _test_block(_test_lba(2)+s/16)[(s%16)*32]=TEST_DELETED;
    }
    _test_image(128,'B',TEST_IMG_FIRST+g_test_img_clusters);
    r=_test_find(start,state);
    test_check(r==FAT_OK&&state[0]==FAT_IMG_MISSING,"lower case name ignored");
    test_check(state[1]==FAT_IMG_OK&&start[1]==_test_lba(TEST_IMG_FIRST+g_test_img_clusters),"image in the second root cluster");

    // an entry starting with 00 ends the directory (FAT rule)
    _test_card(0);
    _test_image(1,'A',TEST_IMG_FIRST);
    r=_test_find(start,state);
    test_check(r==FAT_OK&&state[0]==FAT_IMG_MISSING,"entry behind an end marker is not seen");

    // chain longer than the image
    _test_card(0);
    _test_image(0,'A',TEST_IMG_FIRST);
    _test_fat(TEST_IMG_FIRST+g_test_img_clusters-1,TEST_IMG_FIRST+g_test_img_clusters);
    _test_fat(TEST_IMG_FIRST+g_test_img_clusters,TEST_EOC);
    r=_test_find(start,state);
    test_check(state[0]==FAT_IMG_FRAGMENTED,"chain longer than the size is refused");

    // 32 KB clusters (64 sectors, the PC default for 32 GB), partition type
    // 0B in MBR slot 2
    g_test_spc=64;
    g_test_slot=2;
    g_test_type=0x0B;
    _test_card(0);
    _test_image(0,'A',TEST_IMG_FIRST);
    r=_test_find(start,state);
    test_check(r==FAT_OK&&state[0]==FAT_IMG_OK&&start[0]==_test_lba(TEST_IMG_FIRST),"64 sectors per cluster, type 0B in slot 2");
    test_check(g_test_img_clusters==128,"(builder: 128 clusters per image)");
    g_test_spc=TEST_SPC_DEFAULT;
    g_test_slot=0;
    g_test_type=0x0C;

    // no FAT32
    g_test_card.clear();
    r=_test_find(start,state);
    test_check(r==FAT_ERR_NOFAT,"empty card: FAT_ERR_NOFAT");
    _test_card(0);
    _test_block(TEST_PART_LBA)[82]='X';		// not "FAT32   "
    r=_test_find(start,state);
    test_check(r==FAT_ERR_NOFAT,"FAT16 boot sector: FAT_ERR_NOFAT");

    // read error
    _test_card(0);
    g_test_fail_reads=1;
    r=_test_find(start,state);
    g_test_fail_reads=0;
    test_check(r==FAT_ERR_READ,"read error: FAT_ERR_READ");

    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Block read of the simulated card.
static uint8_t _test_read(uint32_t lba, uint8_t* buf) {
    if (g_test_fail_reads) {
        return 0;
    }
    std::map<uint32_t, std::vector<uint8_t> >::iterator it=g_test_card.find(lba);
    if (it==g_test_card.end()) {
        memset(buf,0,512);
    } else {
        memcpy(buf,&it->second[0],512);
    }
    return 1;
}

// Gives a writable block of the simulated card (created as zeros).
static uint8_t* _test_block(uint32_t lba) {
    std::vector<uint8_t>& b=g_test_card[lba];
    if (b.size()!=512) {
        b.assign(512,0);
    }
    return &b[0];
}

// Puts a 32-bit little-endian value into a block.
static void _test_put32(uint8_t* p, uint32_t v) {
    p[0]=(uint8_t)v;
    p[1]=(uint8_t)(v>>8);
    p[2]=(uint8_t)(v>>16);
    p[3]=(uint8_t)(v>>24);
}

// Builds an empty FAT32 card: MBR (or superfloppy), boot sector, root directory in cluster 2.
static void _test_card(uint8_t superfloppy) {
    g_test_card.clear();
    g_test_part=superfloppy?0:TEST_PART_LBA;
    g_test_img_clusters=FAT_IMAGE_BYTES/(g_test_spc*512UL);
    if (!superfloppy) {
        uint8_t* m=_test_block(0);
        uint8_t* p=&m[446+16*g_test_slot];
        p[4]=g_test_type;
        _test_put32(&p[8],TEST_PART_LBA);
        _test_put32(&p[12],8000000);
        m[510]=0x55;
        m[511]=0xAA;
    }
    uint8_t* b=_test_block(g_test_part);
    b[0]=0xEB;
    b[1]=0x58;
    b[2]=0x90;
    b[11]=0x00;
    b[12]=0x02;								// 512 bytes per sector
    b[13]=g_test_spc;
    b[14]=TEST_RESERVED;
    b[16]=2;
    _test_put32(&b[36],TEST_FAT_SECTORS);
    _test_put32(&b[44],2);
    memcpy(&b[82],"FAT32   ",8);
    b[510]=0x55;
    b[511]=0xAA;
    _test_fat(0,0x0FFFFFF8UL);
    _test_fat(1,TEST_EOC);
    _test_fat(2,TEST_EOC);					// root directory: one cluster
}

// Sets one FAT entry.
static void _test_fat(uint32_t cluster, uint32_t value) {
    uint32_t lba=g_test_part+TEST_RESERVED+cluster/128;
    _test_put32(&_test_block(lba)[(cluster%128)*4],value);
}

// First block of a cluster.
static uint32_t _test_lba(uint32_t cluster) {
    return g_test_part+TEST_RESERVED+2*TEST_FAT_SECTORS+(cluster-2)*g_test_spc;
}

// Writes a directory entry into the root directory.
static void _test_dirent(uint16_t slot, const char* name, uint8_t attr, uint32_t cluster, uint32_t size) {
    uint32_t root=(slot<128)?2:3;			// root clusters 2, then 3
    uint16_t s=(uint16_t)(slot%128);
    uint8_t* e=&_test_block(_test_lba(root)+s/16)[(s%16)*32];
    memcpy(e,name,11);
    e[11]=attr;
    e[20]=(uint8_t)(cluster>>16);
    e[21]=(uint8_t)(cluster>>24);
    e[26]=(uint8_t)cluster;
    e[27]=(uint8_t)(cluster>>8);
    _test_put32(&e[28],size);
}

// Adds an image with a contiguous chain.
static void _test_image(uint16_t slot, char letter, uint32_t first) {
    char name[12];
    memcpy(name,"CPMA    DSK",12);
    name[3]=letter;
    _test_dirent(slot,name,TEST_ATTR_FILE,first,FAT_IMAGE_BYTES);
    for (uint32_t c=0;c<g_test_img_clusters;c++) {
        _test_fat(first+c,(c+1<g_test_img_clusters)?first+c+1:TEST_EOC);
    }
}

// Runs fat_find on the current card.
static uint8_t _test_find(uint32_t* start, uint8_t* state) {
    static uint8_t buf[512];
    return fat_find(_test_read,buf,start,state);
}
