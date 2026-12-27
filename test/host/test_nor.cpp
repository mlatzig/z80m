// #######################################################################
// ###                                                                 ###
// ###              Host Unit Tests - SPI NOR Flash Module             ###
// ###                                                                 ###
// #######################################################################
// Runs firmware/src/nor.cpp against a simulated flash that keeps the real
// rules: program only clears bits, erase sets $FF in 4 KB / 64 KB, both
// need the write enable latch and keep the chip busy for a few status
// reads. Exit code = number of failed checks.
#include "nor.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Simulated flash ===
#define TEST_FLASH_SIZE         0x2000000L	// 32 MB (a 256 Mbit chip)
#define TEST_SECTOR             4096L		// erase sector
#define TEST_BLOCK64            0x10000L	// erase block
#define TEST_PAGE               256L		// program page
#define TEST_BUSY_PROGRAM       3			// status reads while programming
#define TEST_BUSY_ERASE         10			// status reads while erasing
#define TEST_ID_WINBOND         0xEF4019UL	// W25Q256JV
#define TEST_ID_MACRONIX        0xC22019UL	// MX25L25645G
#define TEST_MODE_WINBOND       0x01		// SR3 ADS
#define TEST_MODE_MACRONIX      0x20		// CR 4BYTE

// === Simulated flash: commands and status (independent of nor.cpp) ===
#define TEST_CMD_WRSR           0x01		// write status register 1
#define TEST_CMD_PROGRAM        0x02		// page program
#define TEST_CMD_READ           0x03		// read
#define TEST_CMD_RDSR           0x05		// read status register 1
#define TEST_CMD_WREN           0x06		// write enable
#define TEST_CMD_RDMODE         0x15		// SR3 / configuration register
#define TEST_CMD_ERASE_4K       0x20		// sector erase
#define TEST_CMD_RESET_EN       0x66		// reset enable
#define TEST_CMD_RESET          0x99		// reset
#define TEST_CMD_JEDEC_ID       0x9F		// JEDEC ID
#define TEST_CMD_ERASE_64K      0xD8		// block erase
#define TEST_CMD_EXIT_4B        0xE9		// exit 4-byte mode
#define TEST_SR_BUSY            0x01		// status: busy
#define TEST_SR_WEL             0x02		// status: write enable latch
#define TEST_SR_PROTECT         0x3C		// status: block protect bits
#define TEST_ADDR3              3			// address bytes in 3-byte mode
#define TEST_ADDR4              4			// address bytes in 4-byte mode
#define TEST_ID_BYTES           3			// JEDEC ID bytes after the command
#define TEST_ERASED             0xFF		// erased byte
#define TEST_DIR_FREE           0xE5		// empty directory byte
#define TEST_DIR_SIZE           0x8000L		// directory of a disk (blocks 0-7)
#define TEST_DISKS              4			// A: .. D:
#define TEST_MB                 0x100000L	// bytes per MB
#define TEST_ID_W128            0xEF4018UL	// W25Q128
#define TEST_ID_W64             0xEF4017UL	// W25Q64: too small
#define TEST_ID_OTHER           0x1F4019UL	// another maker
#define TEST_ID_FF              0xFFFFFFUL	// no chip, MISO high
#define TEST_ID_00              0x000000UL	// no chip, MISO low

// === Positions ===
#define TEST_SPARE              (NOR_SIZE-TEST_SECTOR)	// the spare sector
#define TEST_LBA(addr)          ((uint32_t)((addr)/NOR_BLOCK_SIZE)+NOR_LBA_FIRST)

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_test_mem[TEST_FLASH_SIZE];	// the flash array
static uint32_t g_test_id;					// JEDEC ID it answers
static uint8_t g_test_mode_bit;				// its 4-byte mode bit in register $15
static uint8_t g_test_four;					// 1 = in 4-byte mode
static uint8_t g_test_sr;					// protect bits of status register 1
static uint8_t g_test_protect_stuck;		// 1 = WRSR does not clear them
static uint8_t g_test_stuck;				// 1 = busy for good
static uint8_t g_test_sel;					// chip selected
static uint8_t g_test_cmd;					// command of the frame
static uint32_t g_test_n;					// bytes in the frame
static uint32_t g_test_addr;				// address of the frame
static uint8_t g_test_wel;					// write enable latch
static uint8_t g_test_reset_en;				// reset enable seen
static int g_test_busy;						// status reads left while busy
static int g_test_erases;					// erase commands done
static int g_test_programs;					// page programs done
static int g_test_while_busy;				// commands sent while busy (must stay 0)
static uint32_t g_test_ms;					// fake time, +1 per call
static uint8_t g_test_adp;					// 1 = reset leaves it in 4-byte mode (Winbond ADP)
static int g_test_exit4b;					// E9h commands seen
static int g_test_ignore_after;				// programs from this count on are ignored (-1 = off)
static int g_test_progress;					// progress calls of nor_format()

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * SPI hook of the simulated flash.
 *
 * @param b (I) Byte from the controller.
 * @return Byte from the flash.
 */
static uint8_t _test_spi(uint8_t b);

/**
 * Chip select hook: ends a frame and runs program/erase/status writes.
 *
 * @param on (I) 1 = select.
 */
static void _test_cs(uint8_t on);

/**
 * Time hook.
 *
 * @return Fake milliseconds.
 */
static uint32_t _test_time();

/**
 * Progress hook of nor_format(): counts.
 */
static void _test_progress();

/**
 * Fresh chip: all $FF, counters cleared.
 *
 * @param id (I) JEDEC ID.
 * @param mode_bit (I) Its 4-byte mode bit.
 */
static void _test_chip(uint32_t id, uint8_t mode_bit);

/**
 * Fills a block buffer with a pattern.
 *
 * @param buf (O) NOR_BLOCK_SIZE bytes.
 * @param seed (I) Pattern seed.
 */
static void _test_pattern(uint8_t* buf, uint8_t seed);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Entry point.
int main() {
    uint32_t id;
    uint8_t buf[NOR_BLOCK_SIZE];
    uint8_t back[NOR_BLOCK_SIZE];

    // init: IDs
    _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_OK&&id==TEST_ID_MACRONIX,"init: Macronix C22019");
    _test_chip(TEST_ID_WINBOND,TEST_MODE_WINBOND);
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_OK&&id==TEST_ID_WINBOND,"init: Winbond EF4019");
    _test_chip(TEST_ID_W128,TEST_MODE_WINBOND);
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_OK,"init: Winbond 128 Mbit");
    _test_chip(TEST_ID_W64,TEST_MODE_WINBOND);
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_ERR_ID,"init: 64 Mbit refused");
    _test_chip(TEST_ID_FF,0);
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_ERR_ID,"init: no chip (FF) refused");
    _test_chip(TEST_ID_00,0);
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_ERR_ID,"init: no chip (00) refused");
    _test_chip(TEST_ID_OTHER,0);
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_ERR_ID,"init: other maker refused");

    // init: 4-byte mode left, protection cleared
    _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
    g_test_four=1;
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_OK&&!g_test_four,"init: Macronix 4-byte mode left (reset)");
    _test_chip(TEST_ID_WINBOND,TEST_MODE_WINBOND);
    g_test_four=1;
    g_test_adp=1;
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_OK&&!g_test_four&&g_test_exit4b==1,"init: Winbond ADP=1: E9h leaves 4-byte mode");
    _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
    g_test_sr=TEST_SR_PROTECT;
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_OK&&g_test_sr==0,"init: protect bits cleared");
    _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
    g_test_sr=TEST_SR_PROTECT&~(TEST_SR_PROTECT-1);	// one protect bit
    g_test_protect_stuck=1;
    test_check(nor_init(_test_spi,_test_cs,_test_time,&id)==NOR_ERR_PROTECT,"init: stuck protection reported");

    // read/write into erased flash: in place, no erase
    _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
    nor_init(_test_spi,_test_cs,_test_time,&id);
    _test_pattern(buf,1);
    uint32_t a=NOR_DISK_SIZE+5*TEST_SECTOR+NOR_BLOCK_SIZE;	// B:, a block inside a sector
    test_check(nor_write(TEST_LBA(a),buf)==1,"write into erased flash");
    test_check(g_test_erases==0&&g_test_programs==2,"erased flash: two pages, no erase");
    test_check(memcmp(&g_test_mem[a],buf,NOR_BLOCK_SIZE)==0,"erased flash: data in place");
    test_check(nor_read(TEST_LBA(a),back)==1&&memcmp(back,buf,NOR_BLOCK_SIZE)==0,"read back");
    test_check(nor_read(NOR_LBA_FIRST-1,back)==0,"read below the first block refused");
    test_check(nor_read(TEST_LBA(NOR_SIZE),back)==0,"read past 16 MB refused");

    // clearing bits only: still in place
    for (int i=0;i<NOR_BLOCK_SIZE;i++) {
        buf[i]&=0xF0;
    }
    g_test_erases=0;
    test_check(nor_write(TEST_LBA(a),buf)==1&&g_test_erases==0,"only 1->0: in place");
    test_check(memcmp(&g_test_mem[a],buf,NOR_BLOCK_SIZE)==0,"only 1->0: data");

    // overwrite: copy through the spare, the other blocks of the sector kept
    uint8_t before[TEST_SECTOR];
    uint32_t sector=a&~(TEST_SECTOR-1);
    for (int i=0;i<TEST_SECTOR;i++) {
        g_test_mem[sector+i]&=(uint8_t)(i*13+7);	// some content around the block
    }
    memcpy(before,&g_test_mem[sector],TEST_SECTOR);
    _test_pattern(buf,2);
    g_test_erases=0;
    test_check(nor_write(TEST_LBA(a),buf)==1,"overwrite");
    test_check(g_test_erases==2,"overwrite: spare and sector erased");
    test_check(memcmp(&g_test_mem[a],buf,NOR_BLOCK_SIZE)==0,"overwrite: new data");
    test_check(memcmp(&g_test_mem[sector],before,a-sector)==0&&memcmp(&g_test_mem[a+NOR_BLOCK_SIZE],&before[a-sector+NOR_BLOCK_SIZE],TEST_SECTOR-(a-sector)-NOR_BLOCK_SIZE)==0,"overwrite: the other 7 blocks kept");
    test_check(memcmp(&g_test_mem[TEST_SPARE+(a-sector)],buf,NOR_BLOCK_SIZE)==0,"overwrite: went through the spare");
    test_check(g_test_while_busy==0,"no command while busy");

    // refusals
    test_check(nor_write(TEST_LBA(TEST_SPARE),buf)==0,"write into the spare sector refused");
    nor_spare_lock(1);
    _test_pattern(buf,3);
    test_check(nor_write(TEST_LBA(a),buf)==0,"copies locked: overwrite refused");
    test_check(nor_write(TEST_LBA(a+TEST_SECTOR),buf)==1,"copies locked: erased area still written");
    nor_spare_lock(0);
    g_test_stuck=1;
    test_check(nor_write(TEST_LBA(a+2*TEST_SECTOR),buf)==0,"busy for good: write fails");
    g_test_stuck=0;
    g_test_busy=0;

    // a program the chip ignores (protected area): the write fails
    _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
    nor_init(_test_spi,_test_cs,_test_time,&id);
    g_test_ignore_after=0;
    _test_pattern(buf,4);
    test_check(nor_write(TEST_LBA(a),buf)==0,"ignored program: read-back fails the write");
    g_test_ignore_after=-1;

    // the copy back fails: the spare keeps the good sector, reads go there,
    // the next write finishes the job; first and last block of a sector
    for (int blk=0;blk<8;blk+=7) {
        _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
        nor_init(_test_spi,_test_cs,_test_time,&id);
        for (int i=0;i<TEST_SECTOR;i++) {
            g_test_mem[sector+i]=(uint8_t)(i*13+7);
        }
        memcpy(before,&g_test_mem[sector],TEST_SECTOR);
        uint32_t ab=sector+(uint32_t)blk*NOR_BLOCK_SIZE;
        uint32_t other=sector+(uint32_t)(7-blk)*NOR_BLOCK_SIZE;
        _test_pattern(buf,5);
        g_test_ignore_after=g_test_programs+(int)(TEST_SECTOR/TEST_PAGE);	// into the spare ok, back not
        test_check(nor_write(TEST_LBA(ab),buf)==0,blk?"copy back fails (block 7)":"copy back fails (block 0)");
        g_test_ignore_after=-1;
        test_check(nor_read(TEST_LBA(other),back)==1&&memcmp(back,&before[other-sector],NOR_BLOCK_SIZE)==0,"failed copy: the other block reads from the spare");
        test_check(nor_read(TEST_LBA(ab),back)==1&&memcmp(back,buf,NOR_BLOCK_SIZE)==0,"failed copy: the new block reads from the spare");
        test_check(nor_write(TEST_LBA(ab),buf)==1,"write again finishes the copy");
        test_check(memcmp(&g_test_mem[ab],buf,NOR_BLOCK_SIZE)==0&&memcmp(&g_test_mem[other],&before[other-sector],NOR_BLOCK_SIZE)==0,"after the retry: new block and the others in the sector");
    }

    // a pending sector is put back before the spare serves another one
    _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
    nor_init(_test_spi,_test_cs,_test_time,&id);
    for (int i=0;i<TEST_SECTOR;i++) {
        g_test_mem[sector+i]=(uint8_t)(i*13+7);
        g_test_mem[sector+TEST_SECTOR+i]=(uint8_t)(i*5+3);
    }
    memcpy(before,&g_test_mem[sector],TEST_SECTOR);
    _test_pattern(buf,6);
    g_test_ignore_after=g_test_programs+(int)(TEST_SECTOR/TEST_PAGE);
    nor_write(TEST_LBA(sector),buf);
    g_test_ignore_after=-1;
    test_check(nor_write(TEST_LBA(sector+TEST_SECTOR),buf)==1,"next sector written while one was pending");
    test_check(memcmp(&g_test_mem[sector],buf,NOR_BLOCK_SIZE)==0&&memcmp(&g_test_mem[sector+NOR_BLOCK_SIZE],&before[NOR_BLOCK_SIZE],TEST_SECTOR-NOR_BLOCK_SIZE)==0,"the pending sector was put back first");

    // blank: an erased A: sector 0 with a used spare is no blank flash
    _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
    nor_init(_test_spi,_test_cs,_test_time,&id);
    g_test_mem[TEST_SPARE+100]=0x12;
    test_check(nor_blank()==0,"used spare: not blank (interrupted copy)");

    // format and blank
    _test_chip(TEST_ID_MACRONIX,TEST_MODE_MACRONIX);
    nor_init(_test_spi,_test_cs,_test_time,&id);
    test_check(nor_blank()==1,"fresh chip is blank");
    memset(&g_test_mem[3*NOR_DISK_SIZE+100000],0x00,1000);	// old data somewhere
    g_test_progress=0;
    test_check(nor_format(_test_progress)==1,"format");
    test_check(g_test_progress==(int)(NOR_SIZE/TEST_MB),"format: progress once per MB");
    test_check(g_test_erases==(int)(NOR_SIZE/TEST_BLOCK64),"format: 256 block erases");
    int dir_ok=1;
    int data_ok=1;
    for (long d=0;d<TEST_DISKS;d++) {
        for (long i=0;i<TEST_DIR_SIZE;i++) {
            dir_ok&=(g_test_mem[d*NOR_DISK_SIZE+i]==TEST_DIR_FREE);
        }
        for (long i=TEST_DIR_SIZE;i<(long)NOR_DISK_SIZE;i++) {
            data_ok&=(g_test_mem[d*NOR_DISK_SIZE+i]==TEST_ERASED);
        }
    }
    test_check(dir_ok,"format: four directories E5");
    test_check(data_ok,"format: data area erased");
    test_check(nor_blank()==0,"formatted chip is not blank");
    test_check(g_test_while_busy==0,"format: no command while busy");
    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// SPI hook of the simulated flash.
static uint8_t _test_spi(uint8_t b) {
    if (!g_test_sel) {
        return TEST_ERASED;
    }
    g_test_n++;
    if (g_test_n==1) {
        g_test_cmd=b;
        if (g_test_busy>0&&b!=TEST_CMD_RDSR) {
            g_test_while_busy++;
        }
        switch (b) {
            case TEST_CMD_WREN: g_test_wel=1; break;
            case TEST_CMD_EXIT_4B: g_test_four=0; g_test_exit4b++; break;
            case TEST_CMD_RESET_EN: g_test_reset_en=1; break;
            case TEST_CMD_RESET:
                if (g_test_reset_en) {
                    g_test_wel=0;
                    g_test_four=g_test_adp;	// back to the power-up address mode
                }
                break;
            default: break;
        }
        if (b!=TEST_CMD_RESET_EN) {
            g_test_reset_en=(b==TEST_CMD_RESET)?0:g_test_reset_en;
        }
        return TEST_ERASED;
    }
    uint32_t addr_bytes=g_test_four?TEST_ADDR4:TEST_ADDR3;
    switch (g_test_cmd) {
        case TEST_CMD_JEDEC_ID:
            return (g_test_n<=1+TEST_ID_BYTES)?(uint8_t)(g_test_id>>(8*(1+TEST_ID_BYTES-g_test_n))):TEST_ERASED;
        case TEST_CMD_RDSR: {
            uint8_t sr=(uint8_t)(g_test_sr|(g_test_wel?TEST_SR_WEL:0)|((g_test_busy>0||g_test_stuck)?TEST_SR_BUSY:0));
            if (g_test_busy>0) {
                g_test_busy--;
            }
            return sr;
        }
        case TEST_CMD_RDMODE:
            return g_test_four?g_test_mode_bit:0;
        case TEST_CMD_WRSR:
            if (g_test_n==2&&g_test_wel&&!g_test_protect_stuck) {
                g_test_sr=(uint8_t)(b&TEST_SR_PROTECT);
            }
            return TEST_ERASED;
        case TEST_CMD_READ:
        case TEST_CMD_PROGRAM:
        case TEST_CMD_ERASE_4K:
        case TEST_CMD_ERASE_64K:
            if (g_test_n<=1+addr_bytes) {
                g_test_addr=(g_test_addr<<8)|b;
                return TEST_ERASED;
            }
            if (g_test_cmd==TEST_CMD_READ) {
                return g_test_mem[(g_test_addr++)%TEST_FLASH_SIZE];
            }
            if (g_test_cmd==TEST_CMD_PROGRAM&&g_test_wel&&((g_test_ignore_after<0)||(g_test_programs<g_test_ignore_after))) {
                uint32_t page=g_test_addr&~(TEST_PAGE-1);
                uint32_t i=(g_test_addr+(g_test_n-2-addr_bytes))%TEST_PAGE;
                g_test_mem[page+i]&=b;
            }
            return TEST_ERASED;
        default:
            return TEST_ERASED;
    }
}

// Chip select hook: ends a frame and runs program/erase/status writes.
static void _test_cs(uint8_t on) {
    if (on) {
        g_test_sel=1;
        g_test_n=0;
        g_test_addr=0;
        return;
    }
    if (g_test_sel&&g_test_n>=1+TEST_ADDR3&&g_test_wel) {
        if (g_test_cmd==TEST_CMD_PROGRAM) {
            g_test_programs++;
            g_test_busy=TEST_BUSY_PROGRAM;
            g_test_wel=0;
        } else if (g_test_cmd==TEST_CMD_ERASE_4K||g_test_cmd==TEST_CMD_ERASE_64K) {
            long size=(g_test_cmd==TEST_CMD_ERASE_4K)?TEST_SECTOR:TEST_BLOCK64;
            uint32_t base=g_test_addr&~(uint32_t)(size-1);
            memset(&g_test_mem[base],TEST_ERASED,(size_t)size);
            g_test_erases++;
            g_test_busy=TEST_BUSY_ERASE;
            g_test_wel=0;
        }
    }
    if (g_test_sel&&g_test_cmd==TEST_CMD_WRSR&&g_test_n>=2) {
        g_test_wel=0;
    }
    g_test_sel=0;
}

// Time hook.
static uint32_t _test_time() {
    return g_test_ms++;
}

// Progress hook of nor_format(): counts.
static void _test_progress() {
    g_test_progress++;
}

// Fresh chip: all $FF, counters cleared.
static void _test_chip(uint32_t id, uint8_t mode_bit) {
    memset(g_test_mem,TEST_ERASED,sizeof(g_test_mem));
    g_test_id=id;
    g_test_mode_bit=mode_bit;
    g_test_four=0;
    g_test_sr=0;
    g_test_protect_stuck=0;
    g_test_stuck=0;
    g_test_wel=0;
    g_test_busy=0;
    g_test_erases=0;
    g_test_programs=0;
    g_test_while_busy=0;
    g_test_adp=0;
    g_test_exit4b=0;
    g_test_ignore_after=-1;
}

// Fills a block buffer with a pattern.
static void _test_pattern(uint8_t* buf, uint8_t seed) {
    for (int i=0;i<NOR_BLOCK_SIZE;i++) {
        buf[i]=(uint8_t)(i*seed+seed*31+1);
    }
}
