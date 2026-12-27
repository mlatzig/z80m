// #######################################################################
// ###                                                                 ###
// ###           FAT32 (read only): Finding the Disk Images            ###
// ###                                                                 ###
// #######################################################################
#include "fat.h"

#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Blocks ===
#define FAT_BLOCK_SIZE          512			// bytes per block (the only size accepted)
#define FAT_SIG_OFS             510			// offset of the boot signature
#define FAT_SIG_0               0x55		// boot signature, first byte
#define FAT_SIG_1               0xAA		// boot signature, second byte
// nothing cached
#define FAT_NO_BLOCK            0xFFFFFFFFUL

// === MBR ===
#define FAT_MBR_PART_OFS        446			// offset of the first partition entry
#define FAT_MBR_PARTS           4			// entries in the MBR
#define FAT_MBR_ENTRY_SIZE      16			// bytes per entry
#define FAT_MBR_TYPE_OFS        4			// entry: partition type
#define FAT_MBR_LBA_OFS         8			// entry: first block (32 bit)
#define FAT_MBR_TYPE_FAT32      0x0B		// FAT32 (CHS)
#define FAT_MBR_TYPE_FAT32_LBA  0x0C		// FAT32 (LBA)

// === Boot sector (BPB) ===
#define FAT_BPB_JMP_SHORT       0xEB		// first byte: JMP short
#define FAT_BPB_JMP_NEAR        0xE9		// first byte: JMP near
#define FAT_BPB_BYTES_OFS       11			// bytes per sector (16 bit)
#define FAT_BPB_SPC_OFS         13			// sectors per cluster
#define FAT_BPB_RESERVED_OFS    14			// reserved sectors (16 bit)
#define FAT_BPB_FATS_OFS        16			// number of FATs
#define FAT_BPB_FATSZ32_OFS     36			// sectors per FAT (32 bit)
#define FAT_BPB_ROOT_OFS        44			// first cluster of the root directory
#define FAT_BPB_TYPE_OFS        82			// "FAT32   "
#define FAT_BPB_TYPE_LEN        8			// length of the type string

// === Directory ===
#define FAT_DIR_ENTRY_SIZE      32			// bytes per entry
#define FAT_DIR_LETTER_OFS      3			// name byte that holds the disk letter
#define FAT_DIR_ATTR_OFS        11			// attribute byte
#define FAT_DIR_CLUSTER_HI_OFS  20			// first cluster, high word
#define FAT_DIR_CLUSTER_LO_OFS  26			// first cluster, low word
#define FAT_DIR_SIZE_OFS        28			// file size (32 bit)
#define FAT_DIR_END             0x00		// first name byte: no more entries
#define FAT_DIR_DELETED         0xE5		// first name byte: deleted
#define FAT_DIR_ATTR_LFN        0x0F		// attribute: long file name part
#define FAT_DIR_ATTR_SKIP       0x18		// attribute: volume label or directory

// === Root directory ===
#define FAT_ROOT_MAX_CLUSTERS   64			// bound on the root directory chain

// === FAT entries ===
#define FAT_ENTRY_SIZE          4			// bytes per FAT32 entry
// 28 bits are used; end of chain from FAT_EOC on
#define FAT_ENTRY_MASK          0x0FFFFFFFUL
#define FAT_EOC                 0x0FFFFFF8UL
#define FAT_FIRST_CLUSTER       2			// cluster numbers start here

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static fat_read_t g_fat_rd;					// block read hook
static uint8_t* g_fat_buf;					// work buffer
static uint32_t g_fat_cached;				// block now in g_fat_buf (FAT reads)
static uint32_t g_fat_fat;					// first block of the FAT
static uint32_t g_fat_data;					// first block of cluster 2
static uint8_t g_fat_spc;					// sectors per cluster

/************************************************************************/
/* Data                                                                 */
/************************************************************************/
// BPB file system type, and the image name around its letter (in SRAM on
// purpose: 19 bytes, and the host tests have no avr/pgmspace.h)
static const char FAT_TYPE_NAME[] = "FAT32   ";
static const char FAT_NAME_HEAD[] = "CPM";
static const char FAT_NAME_TAIL[] = "    DSK";

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Reads a block into the work buffer.
 *
 * @param lba (I) Block.
 * @return 1 = ok.
 */
static uint8_t _fat_read(uint32_t lba);

/**
 * Reads a little-endian 16-bit value.
 *
 * @param p (I) Bytes.
 * @return Value.
 */
static uint16_t _fat_get16(const uint8_t* p);

/**
 * Reads a little-endian 32-bit value.
 *
 * @param p (I) Bytes.
 * @return Value.
 */
static uint32_t _fat_get32(const uint8_t* p);

/**
 * Tells whether the work buffer holds a usable FAT32 boot sector.
 *
 * @return 1 if it does.
 */
static uint8_t _fat_is_boot();

/**
 * Reads the FAT entry of a cluster.
 *
 * @param cluster (I) Cluster.
 * @param next (O) Next cluster (masked to 28 bits).
 * @return 1 = ok.
 */
static uint8_t _fat_next(uint32_t cluster, uint32_t* next);

/**
 * Tells which image a directory entry names.
 *
 * @param e (I) Directory entry.
 * @return 0..FAT_IMAGES-1, or FAT_IMAGES for none.
 */
static uint8_t _fat_image_of(const uint8_t* e);

/**
 * Checks that an image's chain is consecutive and exactly as long as the image.
 *
 * @param first (I) First cluster.
 * @param state (O) FAT_IMG_OK or FAT_IMG_FRAGMENTED.
 * @return 1 = ok, 0 = read error.
 */
static uint8_t _fat_check_chain(uint32_t first, uint8_t* state);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Finds the disk images.
uint8_t fat_find(fat_read_t rd, uint8_t* buf, uint32_t* start, uint8_t* state) {
    uint32_t first[FAT_IMAGES];
    uint32_t size[FAT_IMAGES];
    g_fat_rd=rd;
    g_fat_buf=buf;
    g_fat_cached=FAT_NO_BLOCK;
    for (uint8_t i=0;i<FAT_IMAGES;i++) {
        start[i]=0;
        state[i]=FAT_IMG_MISSING;
        first[i]=0;
        size[i]=0;
    }

    // boot sector: block 0 (superfloppy) or the first FAT32 partition
    if (!_fat_read(0)) {
        return FAT_ERR_READ;
    }
    if ((buf[FAT_SIG_OFS]!=FAT_SIG_0)||(buf[FAT_SIG_OFS+1]!=FAT_SIG_1)) {
        return FAT_ERR_NOFAT;
    }
    uint32_t part=0;
    if (!_fat_is_boot()) {
        uint8_t found=0;
        for (uint8_t p=0;(p<FAT_MBR_PARTS)&&!found;p++) {
            const uint8_t* e=&buf[FAT_MBR_PART_OFS+p*FAT_MBR_ENTRY_SIZE];
            if ((e[FAT_MBR_TYPE_OFS]==FAT_MBR_TYPE_FAT32)||(e[FAT_MBR_TYPE_OFS]==FAT_MBR_TYPE_FAT32_LBA)) {
                part=_fat_get32(&e[FAT_MBR_LBA_OFS]);
                found=1;
            }
        }
        if (!found) {
            return FAT_ERR_NOFAT;
        }
        if (!_fat_read(part)) {
            return FAT_ERR_READ;
        }
        if (!_fat_is_boot()) {
            return FAT_ERR_NOFAT;
        }
    }
    g_fat_spc=buf[FAT_BPB_SPC_OFS];
    g_fat_fat=part+_fat_get16(&buf[FAT_BPB_RESERVED_OFS]);
    g_fat_data=g_fat_fat+(uint32_t)buf[FAT_BPB_FATS_OFS]*_fat_get32(&buf[FAT_BPB_FATSZ32_OFS]);
    uint32_t cluster=_fat_get32(&buf[FAT_BPB_ROOT_OFS])&FAT_ENTRY_MASK;

    // root directory: remember the first cluster and size of each image
    uint8_t end=0;
    for (uint8_t n=0;(n<FAT_ROOT_MAX_CLUSTERS)&&!end;n++) {
        if ((cluster<FAT_FIRST_CLUSTER)||(cluster>=FAT_EOC)) {
            break;
        }
        uint32_t lba=g_fat_data+(cluster-FAT_FIRST_CLUSTER)*g_fat_spc;
        for (uint8_t s=0;(s<g_fat_spc)&&!end;s++) {
            if (!_fat_read(lba+s)) {
                return FAT_ERR_READ;
            }
            for (uint16_t o=0;o<FAT_BLOCK_SIZE;o+=FAT_DIR_ENTRY_SIZE) {
                const uint8_t* e=&buf[o];
                if (e[0]==FAT_DIR_END) {
                    end=1;
                    break;
                }
                if ((e[0]==FAT_DIR_DELETED)||(e[FAT_DIR_ATTR_OFS]==FAT_DIR_ATTR_LFN)||(e[FAT_DIR_ATTR_OFS]&FAT_DIR_ATTR_SKIP)) {
                    continue;
                }
                uint8_t i=_fat_image_of(e);
                if ((i<FAT_IMAGES)&&(state[i]==FAT_IMG_MISSING)&&(first[i]==0)) {
                    first[i]=((uint32_t)_fat_get16(&e[FAT_DIR_CLUSTER_HI_OFS])<<16)|_fat_get16(&e[FAT_DIR_CLUSTER_LO_OFS]);
                    size[i]=_fat_get32(&e[FAT_DIR_SIZE_OFS]);
                    // found; the size and chain checks below refine the state
                    state[i]=FAT_IMG_SIZE;
                }
            }
        }
        if (!end&&!_fat_next(cluster,&cluster)) {
            return FAT_ERR_READ;
        }
    }

    // size and contiguity
    for (uint8_t i=0;i<FAT_IMAGES;i++) {
        if (state[i]==FAT_IMG_MISSING) {
            continue;
        }
        if ((size[i]!=FAT_IMAGE_BYTES)||(first[i]<FAT_FIRST_CLUSTER)) {
            state[i]=FAT_IMG_SIZE;
            continue;
        }
        if (!_fat_check_chain(first[i],&state[i])) {
            return FAT_ERR_READ;
        }
        if (state[i]==FAT_IMG_OK) {
            start[i]=g_fat_data+(first[i]-FAT_FIRST_CLUSTER)*g_fat_spc;
        }
    }
    return FAT_OK;
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Reads a block into the work buffer.
static uint8_t _fat_read(uint32_t lba) {
    if (lba==g_fat_cached) {
        return 1;
    }
    g_fat_cached=FAT_NO_BLOCK;
    if (!g_fat_rd(lba,g_fat_buf)) {
        return 0;
    }
    g_fat_cached=lba;
    return 1;
}

// Reads a little-endian 16-bit value.
static uint16_t _fat_get16(const uint8_t* p) {
    return (uint16_t)(p[0]|((uint16_t)p[1]<<8));
}

// Reads a little-endian 32-bit value.
static uint32_t _fat_get32(const uint8_t* p) {
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}

// Tells whether the work buffer holds a usable FAT32 boot sector.
static uint8_t _fat_is_boot() {
    const uint8_t* b=g_fat_buf;
    return (uint8_t)(((b[0]==FAT_BPB_JMP_SHORT)||(b[0]==FAT_BPB_JMP_NEAR))
        &&(_fat_get16(&b[FAT_BPB_BYTES_OFS])==FAT_BLOCK_SIZE)
        &&(b[FAT_BPB_SPC_OFS]!=0)
        &&(b[FAT_BPB_FATS_OFS]!=0)
        &&(memcmp(&b[FAT_BPB_TYPE_OFS],FAT_TYPE_NAME,FAT_BPB_TYPE_LEN)==0));
}

// Reads the FAT entry of a cluster.
static uint8_t _fat_next(uint32_t cluster, uint32_t* next) {
    uint32_t per=FAT_BLOCK_SIZE/FAT_ENTRY_SIZE;
    if (!_fat_read(g_fat_fat+cluster/per)) {
        return 0;
    }
    *next=_fat_get32(&g_fat_buf[(cluster%per)*FAT_ENTRY_SIZE])&FAT_ENTRY_MASK;
    return 1;
}

// Tells which image a directory entry names.
static uint8_t _fat_image_of(const uint8_t* e) {
    if ((memcmp(e,FAT_NAME_HEAD,FAT_DIR_LETTER_OFS)!=0)||(memcmp(&e[FAT_DIR_LETTER_OFS+1],FAT_NAME_TAIL,sizeof(FAT_NAME_TAIL)-1)!=0)) {
        return FAT_IMAGES;
    }
    if ((e[FAT_DIR_LETTER_OFS]<'A')||(e[FAT_DIR_LETTER_OFS]>=(uint8_t)('A'+FAT_IMAGES))) {
        return FAT_IMAGES;
    }
    return (uint8_t)(e[FAT_DIR_LETTER_OFS]-'A');
}

// Checks that an image's chain is consecutive and exactly as long as the image.
static uint8_t _fat_check_chain(uint32_t first, uint8_t* state) {
    uint32_t bytes=(uint32_t)g_fat_spc*FAT_BLOCK_SIZE;
    uint32_t clusters=(FAT_IMAGE_BYTES+bytes-1)/bytes;
    uint32_t c=first;
    uint32_t next;
    *state=FAT_IMG_FRAGMENTED;
    for (uint32_t i=1;i<clusters;i++) {
        if (!_fat_next(c,&next)) {
            return 0;
        }
        if (next!=c+1) {
            return 1;
        }
        c=next;
    }
    if (!_fat_next(c,&next)) {
        return 0;
    }
    if (next>=FAT_EOC) {
        *state=FAT_IMG_OK;
    }
    return 1;
}
