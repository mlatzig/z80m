// #######################################################################
// ###                                                                 ###
// ###         cpmput - Files to and from a Z80M CP/M Disk Image       ###
// ###                                                                 ###
// #######################################################################
// Usage:
//   cpmput -n <image>                   new empty image (4 MB of E5)
//   cpmput <image> <file>...            put files (user 0)
//   cpmput -l <image>                   list the files
//   cpmput -g <image> <NAME.EXT> <out>  get a file
//
// Disk format of Z80M (tools/diskdefs, diskdef z80m): 1024 tracks x 32
// sectors x 128 bytes, no system tracks, 4 KB blocks, 1024 directory
// entries in blocks 0-7, 16-bit block numbers (8 per entry), EXM 1: one
// directory entry holds two logical 16 KB extents (32 KB). The image is
// linear: block b starts at byte b*4096.
//
// Plain C99, built with the host compiler.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Geometry ===
#define CPMPUT_IMAGE_BYTES      4194304L	// 1024 x 32 x 128
#define CPMPUT_BLOCK_SIZE       4096		// bytes per allocation block
#define CPMPUT_BLOCK_COUNT      1024		// DSM+1
#define CPMPUT_DIR_BLOCK_COUNT  8			// AL0 = $FF: blocks 0-7 hold the directory
#define CPMPUT_RECORD_SIZE      128			// bytes per CP/M record

// === Directory entry ===
#define CPMPUT_ENTRY_COUNT      1024		// DRM+1
#define CPMPUT_ENTRY_SIZE       32			// bytes per entry
#define CPMPUT_ENTRY_BLOCKS     8			// block pointers per entry
#define CPMPUT_ENTRY_EXTENTS    2			// logical 16 KB extents per entry (EXM 1)
#define CPMPUT_ENTRY_RECORDS    256			// records per entry
#define CPMPUT_EXTENT_RECORDS   128			// records per logical extent
#define CPMPUT_OFS_USER         0			// user number (CPMPUT_USER_FREE = free)
#define CPMPUT_OFS_NAME         1			// 8 + 3 name bytes
#define CPMPUT_OFS_EX           12			// extent, low 5 bits
#define CPMPUT_OFS_S2           14			// extent, high bits
#define CPMPUT_OFS_RC           15			// records in the last extent
#define CPMPUT_OFS_AL           16			// block pointers, 16 bit each
#define CPMPUT_NAME_LEN         11			// 8.3 without the dot
#define CPMPUT_EXT_OFS          8			// name byte where the type starts
#define CPMPUT_EX_MASK          0x1F		// EX holds the low 5 bits of the extent
#define CPMPUT_S2_SHIFT         5			// S2 holds the bits above them
#define CPMPUT_ATTR_MASK        0x7F		// name bytes without attribute bits (R/O, SYS)

// === Values ===
#define CPMPUT_USER0            0			// the user the files go to
#define CPMPUT_USER_FREE        0xE5		// user byte of a free entry
#define CPMPUT_EOF              0x1A		// pads the last record

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
// the whole image
static uint8_t g_cpmput_img[CPMPUT_IMAGE_BYTES];
// a file to put (one byte more to see an oversize file)
static uint8_t g_cpmput_data[CPMPUT_IMAGE_BYTES+1];
static uint8_t g_cpmput_used[CPMPUT_BLOCK_COUNT];	// blocks in use

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Loads the image file.
 *
 * @param path (I) Image file.
 * @return 1 = ok.
 */
static int _cpmput_load(const char* path);

/**
 * Writes the image file back.
 *
 * @param path (I) Image file.
 * @param create (I) 1 = write a new file (truncates), 0 = overwrite in place.
 * @return 1 = ok.
 */
static int _cpmput_save(const char* path, int create);

/**
 * Converts a file name to the 11 bytes of a directory entry.
 *
 * @param name (I) File name, a path is cut off.
 * @param out (O) 11 bytes, upper case, space padded.
 * @return 1 = valid 8.3 name.
 */
static int _cpmput_name(const char* name, uint8_t* out);

/**
 * Tells whether two 11-byte names are the same, attribute bits ignored.
 *
 * @param a (I) Name.
 * @param b (I) Name.
 * @return 1 if equal.
 */
static int _cpmput_same(const uint8_t* a, const uint8_t* b);

/**
 * Gives the address of a directory entry.
 *
 * @param i (I) Entry 0..CPMPUT_ENTRY_COUNT-1.
 * @return The 32 bytes.
 */
static uint8_t* _cpmput_entry(int i);

/**
 * Gives the extent number of an entry (S2 and EX together).
 *
 * @param e (I) Entry.
 * @return Extent number.
 */
static int _cpmput_extent(const uint8_t* e);

/**
 * Puts one file onto the image.
 *
 * @param path (I) Host file.
 * @return 1 = ok.
 */
static int _cpmput_put(const char* path);

/**
 * Lists the files of the image.
 */
static void _cpmput_list(void);

/**
 * Writes one file of the image to a host file.
 *
 * @param name (I) CP/M name.
 * @param out (I) Host file.
 * @return 1 = ok.
 */
static int _cpmput_get(const char* name, const char* out);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Entry point.
int main(int argc, char** argv) {
    if ((argc==3)&&(strcmp(argv[1],"-n")==0)) {
        memset(g_cpmput_img,CPMPUT_USER_FREE,sizeof(g_cpmput_img));
        return _cpmput_save(argv[2],1)?0:1;
    }
    if ((argc==3)&&(strcmp(argv[1],"-l")==0)) {
        if (!_cpmput_load(argv[2])) {
            return 1;
        }
        _cpmput_list();
        return 0;
    }
    if ((argc==5)&&(strcmp(argv[1],"-g")==0)) {
        if (!_cpmput_load(argv[2])) {
            return 1;
        }
        return _cpmput_get(argv[3],argv[4])?0:1;
    }
    if ((argc>=3)&&(argv[1][0]!='-')) {
        if (!_cpmput_load(argv[1])) {
            return 1;
        }
        for (int i=2;i<argc;i++) {
            if (!_cpmput_put(argv[i])) {
                return 1;
            }
        }
        return _cpmput_save(argv[1],0)?0:1;
    }
    fprintf(stderr,"usage: cpmput -n <image> | <image> <file>... | -l <image> | -g <image> <NAME.EXT> <out>\n");
    return 1;
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Loads the image file.
static int _cpmput_load(const char* path) {
    FILE* f=fopen(path,"rb");
    if (!f) {
        fprintf(stderr,"cpmput: cannot open %s\n",path);
        return 0;
    }
    size_t n=fread(g_cpmput_img,1,sizeof(g_cpmput_img),f);
    int extra=fgetc(f);
    fclose(f);
    if ((n!=sizeof(g_cpmput_img))||(extra!=EOF)) {
        fprintf(stderr,"cpmput: %s is not %ld bytes\n",path,CPMPUT_IMAGE_BYTES);
        return 0;
    }
    return 1;
}

// Writes the image file back.
static int _cpmput_save(const char* path, int create) {
    FILE* f=fopen(path,create?"wb":"r+b");
    if (!f) {
        fprintf(stderr,"cpmput: cannot write %s\n",path);
        return 0;
    }
    size_t n=fwrite(g_cpmput_img,1,sizeof(g_cpmput_img),f);
    if ((fclose(f)!=0)||(n!=sizeof(g_cpmput_img))) {
        fprintf(stderr,"cpmput: write error on %s\n",path);
        return 0;
    }
    return 1;
}

// Converts a file name to the 11 bytes of a directory entry.
static int _cpmput_name(const char* name, uint8_t* out) {
    const char* base=name;
    for (const char* p=name;*p;p++) {
        if ((*p=='/')||(*p=='\\')||(*p==':')) {
            base=p+1;
        }
    }
    memset(out,' ',CPMPUT_NAME_LEN);
    int i=0;
    int part=0;
    for (const char* p=base;*p;p++) {
        unsigned char c=(unsigned char)toupper((unsigned char)*p);
        if (c=='.') {
            if (part) {
                return 0;
            }
            part=1;
            i=CPMPUT_EXT_OFS;
            continue;
        }
        if ((c<=' ')||(c>'~')||strchr("<>,;:=?*[]",c)) {
            return 0;
        }
        if ((part==0)&&(i>=CPMPUT_EXT_OFS)) {
            return 0;
        }
        if ((part==1)&&(i>=CPMPUT_NAME_LEN)) {
            return 0;
        }
        out[i++]=c;
    }
    return out[0]!=' ';
}

// Tells whether two 11-byte names are the same, attribute bits ignored.
static int _cpmput_same(const uint8_t* a, const uint8_t* b) {
    for (int i=0;i<CPMPUT_NAME_LEN;i++) {
        if ((a[i]&CPMPUT_ATTR_MASK)!=(b[i]&CPMPUT_ATTR_MASK)) {
            return 0;
        }
    }
    return 1;
}

// Gives the address of a directory entry.
static uint8_t* _cpmput_entry(int i) {
    return &g_cpmput_img[i*CPMPUT_ENTRY_SIZE];
}

// Gives the extent number of an entry (S2 and EX together).
static int _cpmput_extent(const uint8_t* e) {
    return (e[CPMPUT_OFS_S2]<<CPMPUT_S2_SHIFT)|(e[CPMPUT_OFS_EX]&CPMPUT_EX_MASK);
}

// Puts one file onto the image.
static int _cpmput_put(const char* path) {
    uint8_t name[CPMPUT_NAME_LEN];
    if (!_cpmput_name(path,name)) {
        fprintf(stderr,"cpmput: %s is no 8.3 name\n",path);
        return 0;
    }
    for (int i=0;i<CPMPUT_ENTRY_COUNT;i++) {
        uint8_t* e=_cpmput_entry(i);
        if ((e[CPMPUT_OFS_USER]==CPMPUT_USER0)&&_cpmput_same(&e[CPMPUT_OFS_NAME],name)) {
            fprintf(stderr,"cpmput: %.11s is already on the image\n",(const char*)name);
            return 0;
        }
    }

    FILE* f=fopen(path,"rb");
    if (!f) {
        fprintf(stderr,"cpmput: cannot open %s\n",path);
        return 0;
    }
    size_t size=fread(g_cpmput_data,1,sizeof(g_cpmput_data),f);
    fclose(f);
    long records=(long)((size+CPMPUT_RECORD_SIZE-1)/CPMPUT_RECORD_SIZE);
    memset(&g_cpmput_data[size],CPMPUT_EOF,(size_t)(records*CPMPUT_RECORD_SIZE)-size);

    // free blocks: everything not named in a used entry, minus the directory
    memset(g_cpmput_used,0,sizeof(g_cpmput_used));
    for (int b=0;b<CPMPUT_DIR_BLOCK_COUNT;b++) {
        g_cpmput_used[b]=1;
    }
    for (int i=0;i<CPMPUT_ENTRY_COUNT;i++) {
        uint8_t* e=_cpmput_entry(i);
        if (e[CPMPUT_OFS_USER]==CPMPUT_USER_FREE) {
            continue;
        }
        for (int k=0;k<CPMPUT_ENTRY_BLOCKS;k++) {
            int b=e[CPMPUT_OFS_AL+2*k]|(e[CPMPUT_OFS_AL+2*k+1]<<8);
            if ((b>0)&&(b<CPMPUT_BLOCK_COUNT)) {
                g_cpmput_used[b]=1;
            }
        }
    }

    long blocks=(records*CPMPUT_RECORD_SIZE+CPMPUT_BLOCK_SIZE-1)/CPMPUT_BLOCK_SIZE;
    long entries=(records==0)?1:(records+CPMPUT_ENTRY_RECORDS-1)/CPMPUT_ENTRY_RECORDS;
    int freeb=0;
    int freee=0;
    for (int b=0;b<CPMPUT_BLOCK_COUNT;b++) {
        freeb+=!g_cpmput_used[b];
    }
    for (int i=0;i<CPMPUT_ENTRY_COUNT;i++) {
        freee+=(_cpmput_entry(i)[CPMPUT_OFS_USER]==CPMPUT_USER_FREE);
    }
    if ((blocks>freeb)||(entries>freee)) {
        fprintf(stderr,"cpmput: no room for %s (%ld blocks, %ld entries needed)\n",path,blocks,entries);
        return 0;
    }

    int nextb=0;
    int nexte=0;
    long rec=0;
    for (long x=0;x<entries;x++) {
        while (_cpmput_entry(nexte)[CPMPUT_OFS_USER]!=CPMPUT_USER_FREE) {
            nexte++;
        }
        uint8_t* e=_cpmput_entry(nexte);
        memset(e,0,CPMPUT_ENTRY_SIZE);
        memcpy(&e[CPMPUT_OFS_NAME],name,CPMPUT_NAME_LEN);
        long r=records-rec;
        if (r>CPMPUT_ENTRY_RECORDS) {
            r=CPMPUT_ENTRY_RECORDS;
        }
        // EX/S2 name the last logical extent this entry reaches; RC counts
        // the records in that extent
        long last=(r==0)?0:(r-1)/CPMPUT_EXTENT_RECORDS;
        long ext=x*CPMPUT_ENTRY_EXTENTS+last;
        e[CPMPUT_OFS_EX]=(uint8_t)(ext&CPMPUT_EX_MASK);
        e[CPMPUT_OFS_S2]=(uint8_t)(ext>>CPMPUT_S2_SHIFT);
        e[CPMPUT_OFS_RC]=(uint8_t)(r-last*CPMPUT_EXTENT_RECORDS);
        long bytes=r*CPMPUT_RECORD_SIZE;
        for (int k=0;(k<CPMPUT_ENTRY_BLOCKS)&&(bytes>0);k++) {
            while (g_cpmput_used[nextb]) {
                nextb++;
            }
            g_cpmput_used[nextb]=1;
            e[CPMPUT_OFS_AL+2*k]=(uint8_t)nextb;
            e[CPMPUT_OFS_AL+2*k+1]=(uint8_t)(nextb>>8);
            long chunk=(bytes>CPMPUT_BLOCK_SIZE)?CPMPUT_BLOCK_SIZE:bytes;
            memcpy(&g_cpmput_img[(long)nextb*CPMPUT_BLOCK_SIZE],&g_cpmput_data[rec*CPMPUT_RECORD_SIZE],(size_t)chunk);
            rec+=chunk/CPMPUT_RECORD_SIZE;
            bytes-=chunk;
        }
    }
    printf("put %.8s.%.3s: %ld records, %ld blocks, %ld entries\n",(const char*)name,(const char*)&name[CPMPUT_EXT_OFS],records,blocks,entries);
    return 1;
}

// Lists the files of the image.
static void _cpmput_list(void) {
    for (int i=0;i<CPMPUT_ENTRY_COUNT;i++) {
        uint8_t* e=_cpmput_entry(i);
        // the first entry of each user-0 file only
        if ((e[CPMPUT_OFS_USER]!=CPMPUT_USER0)||(_cpmput_extent(e)/CPMPUT_ENTRY_EXTENTS!=0)) {
            continue;
        }
        long records=0;
        for (int j=0;j<CPMPUT_ENTRY_COUNT;j++) {
            uint8_t* f=_cpmput_entry(j);
            if ((f[CPMPUT_OFS_USER]==CPMPUT_USER0)&&(_cpmput_same(&f[CPMPUT_OFS_NAME],&e[CPMPUT_OFS_NAME]))) {
                long r=(long)(_cpmput_extent(f)%CPMPUT_ENTRY_EXTENTS)*CPMPUT_EXTENT_RECORDS+f[CPMPUT_OFS_RC];
                records+=r;
            }
        }
        const char* n=(const char*)&e[CPMPUT_OFS_NAME];
        printf("%.8s.%.3s %6ld records %8ld bytes\n",n,n+CPMPUT_EXT_OFS,records,records*CPMPUT_RECORD_SIZE);
    }
}

// Writes one file of the image to a host file.
static int _cpmput_get(const char* name, const char* out) {
    uint8_t want[CPMPUT_NAME_LEN];
    if (!_cpmput_name(name,want)) {
        fprintf(stderr,"cpmput: %s is no 8.3 name\n",name);
        return 0;
    }
    FILE* f=fopen(out,"wb");
    if (!f) {
        fprintf(stderr,"cpmput: cannot write %s\n",out);
        return 0;
    }
    int found=0;
    for (int x=0;;x++) {
        uint8_t* e=NULL;
        for (int i=0;i<CPMPUT_ENTRY_COUNT;i++) {
            uint8_t* c=_cpmput_entry(i);
            if ((c[CPMPUT_OFS_USER]==CPMPUT_USER0)&&(_cpmput_same(&c[CPMPUT_OFS_NAME],want))&&(_cpmput_extent(c)/CPMPUT_ENTRY_EXTENTS==x)) {
                e=c;
            }
        }
        if (!e) {
            break;
        }
        found=1;
        long r=(long)(_cpmput_extent(e)%CPMPUT_ENTRY_EXTENTS)*CPMPUT_EXTENT_RECORDS+e[CPMPUT_OFS_RC];
        for (int k=0;(k<CPMPUT_ENTRY_BLOCKS)&&(r>0);k++) {
            int b=e[CPMPUT_OFS_AL+2*k]|(e[CPMPUT_OFS_AL+2*k+1]<<8);
            long n=(r>CPMPUT_BLOCK_SIZE/CPMPUT_RECORD_SIZE)?CPMPUT_BLOCK_SIZE/CPMPUT_RECORD_SIZE:r;
            fwrite(&g_cpmput_img[(long)b*CPMPUT_BLOCK_SIZE],1,(size_t)(n*CPMPUT_RECORD_SIZE),f);
            r-=n;
        }
    }
    fclose(f);
    if (!found) {
        fprintf(stderr,"cpmput: %s not found\n",name);
        return 0;
    }
    return 1;
}
