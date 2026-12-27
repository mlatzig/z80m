// #######################################################################
// ###                                                                 ###
// ###               SPI NOR Flash on JP4 (the Four Disks)             ###
// ###                                                                 ###
// #######################################################################
#include "nor.h"

#include <stddef.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Commands (common to Winbond and Macronix) ===
#define NOR_CMD_WRSR            0x01		// write status register 1
#define NOR_CMD_PROGRAM         0x02		// page program
#define NOR_CMD_READ            0x03		// read data
#define NOR_CMD_RDSR            0x05		// read status register 1
#define NOR_CMD_WREN            0x06		// write enable
#define NOR_CMD_RDMODE          0x15		// Winbond SR3 / Macronix configuration register
#define NOR_CMD_ERASE_4K        0x20		// sector erase
#define NOR_CMD_RESET_EN        0x66		// reset enable
#define NOR_CMD_RESET           0x99		// reset
#define NOR_CMD_JEDEC_ID        0x9F		// read JEDEC ID
#define NOR_CMD_ERASE_64K       0xD8		// block erase
#define NOR_CMD_EXIT_4B         0xE9		// exit 4-byte address mode

// === Status register 1 ===
#define NOR_SR_BUSY             0x01		// erase or program running
#define NOR_SR_WEL              0x02		// write enable latch
#define NOR_SR_PROTECT          0x3C		// block protect bits (Macronix BP0-BP3, Winbond BP0-BP2 + TB)
#define NOR_SR_CLEAR            0x00		// status register 1 written: no protection

// === IDs ===
#define NOR_MFR_WINBOND         0xEF		// manufacturer byte
#define NOR_MFR_MACRONIX        0xC2		// manufacturer byte
#define NOR_CAPA_128M           0x18		// capacity byte of 128 Mbit
#define NOR_CAPA_NONE           0xFF		// no chip (MISO high)
#define NOR_MODE_WINBOND        0x01		// SR3 ADS: 4-byte mode
#define NOR_MODE_MACRONIX       0x20		// CR 4BYTE: 4-byte mode

// === Geometry ===
#define NOR_PAGE_SIZE           256			// program page
#define NOR_SECTOR_SIZE         NOR_SPARE_SIZE	// erase sector
#define NOR_ERASE_64K_SIZE      0x10000UL	// erase block
#define NOR_DIR_SIZE            0x8000UL	// directory of a disk: blocks 0-7
#define NOR_DISK_COUNT          4			// A: .. D:
#define NOR_PROGRESS_BLOCKS     16			// 64 KB blocks per progress call (1 MB)
#define NOR_DIR_FREE            0xE5		// byte of an empty directory
#define NOR_ERASED              0xFF		// byte of erased flash
#define NOR_RECORD_SIZE         128			// a CP/M record (nor_blank())
#define NOR_ID_BYTES            3			// manufacturer, type, capacity
#define NOR_NONE                0xFFFFFFFFUL	// no sector waits for its copy back

// === Time limits (ms; the datasheets' maxima with a margin) ===
#define NOR_MS_PROGRAM          5			// page program (max 3 ms)
#define NOR_MS_ERASE_4K         500			// sector erase (max 400 ms)
#define NOR_MS_ERASE_64K        2500		// block erase (max 2000 ms)
#define NOR_MS_WRSR             100			// status write (max 40 ms)
#define NOR_MS_RESET            2			// after the software reset (tRST 30 us)

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static nor_spi_t g_nor_spi;					// SPI byte
static nor_cs_t g_nor_cs;					// chip select
static nor_ms_t g_nor_ms;					// time
static uint8_t g_nor_locked;				// 1 = copies refused
static uint8_t g_nor_page[NOR_PAGE_SIZE];	// one page on its way
static uint32_t g_nor_pending;				// sector whose good content is only in the spare (copy back failed)

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Sends a one-byte command in a frame of its own.
 *
 * @param cmd (I) Command.
 */
static void _nor_cmd(uint8_t cmd);

/**
 * Reads a one-byte register.
 *
 * @param cmd (I) Read command.
 * @return The register.
 */
static uint8_t _nor_reg(uint8_t cmd);

/**
 * Selects the flash and sends a command with a 24-bit address (frame stays open).
 *
 * @param cmd (I) Command.
 * @param addr (I) Byte address.
 */
static void _nor_addr(uint8_t cmd, uint32_t addr);

/**
 * Waits until the flash is not busy.
 *
 * @param limit (I) Milliseconds.
 * @return 1 = ready, 0 = still busy.
 */
static uint8_t _nor_wait(uint16_t limit);

/**
 * Sets the write enable latch.
 *
 * @return 1 = set, 0 = the flash did not take it.
 */
static uint8_t _nor_wren();

/**
 * Reads bytes.
 *
 * @param addr (I) Byte address.
 * @param dst (O) Destination.
 * @param n (I) Bytes.
 */
static void _nor_read(uint32_t addr, uint8_t* dst, uint16_t n);

/**
 * Programs one page and reads it back.
 *
 * @param addr (I) Byte address, page aligned.
 * @param src (I) NOR_PAGE_SIZE bytes.
 * @return 1 = ok, 0 = timeout or the page reads back different.
 */
static uint8_t _nor_program(uint32_t addr, const uint8_t* src);

/**
 * Erases a sector or a 64 KB block.
 *
 * @param cmd (I) NOR_CMD_ERASE_4K or NOR_CMD_ERASE_64K.
 * @param addr (I) Byte address, aligned.
 * @param limit (I) Milliseconds.
 * @return 1 = ok.
 */
static uint8_t _nor_erase(uint8_t cmd, uint32_t addr, uint16_t limit);

/**
 * Tells whether a page buffer holds only erased bytes.
 *
 * @param p (I) NOR_PAGE_SIZE bytes.
 * @return 1 if all are NOR_ERASED.
 */
static uint8_t _nor_is_erased(const uint8_t* p);

/**
 * Copies a sector page by page, two pages taken from new data.
 *
 * @param from (I) Source sector address.
 * @param to (I) Destination sector address (erased).
 * @param ofs (I) Offset of the new block in the sector.
 * @param buf (I) NOR_BLOCK_SIZE bytes of new data, or NULL for a plain copy.
 * @return 1 = ok.
 */
static uint8_t _nor_copy(uint32_t from, uint32_t to, uint16_t ofs, const uint8_t* buf);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Sets the hooks, resets the flash, checks its ID, leaves 4-byte mode and clears the block protection.
uint8_t nor_init(nor_spi_t spi, nor_cs_t cs, nor_ms_t ms, uint32_t* id) {
    g_nor_spi=spi;
    g_nor_cs=cs;
    g_nor_ms=ms;
    g_nor_locked=0;
    g_nor_pending=NOR_NONE;
    _nor_cmd(NOR_CMD_RESET_EN);
    _nor_cmd(NOR_CMD_RESET);
    uint32_t t=g_nor_ms();
    while ((g_nor_ms()-t)<NOR_MS_RESET) {
    }

    g_nor_cs(1);
    g_nor_spi(NOR_CMD_JEDEC_ID);
    uint32_t v=0;
    for (uint8_t i=0;i<NOR_ID_BYTES;i++) {
        v=(v<<8)|g_nor_spi(NOR_ERASED);
    }
    g_nor_cs(0);
    *id=v;
    uint8_t mfr=(uint8_t)(v>>16);
    uint8_t capa=(uint8_t)v;
    uint8_t mode;
    if (mfr==NOR_MFR_WINBOND) {
        mode=NOR_MODE_WINBOND;
    } else if (mfr==NOR_MFR_MACRONIX) {
        mode=NOR_MODE_MACRONIX;
    } else {
        return NOR_ERR_ID;
    }
    if ((capa<NOR_CAPA_128M)||(capa==NOR_CAPA_NONE)) {
        return NOR_ERR_ID;
    }

    if (_nor_reg(NOR_CMD_RDMODE)&mode) {
        _nor_cmd(NOR_CMD_EXIT_4B);
        if (_nor_reg(NOR_CMD_RDMODE)&mode) {
            return NOR_ERR_MODE;
        }
    }
    if (_nor_reg(NOR_CMD_RDSR)&NOR_SR_PROTECT) {
        if (_nor_wren()) {
            g_nor_cs(1);
            g_nor_spi(NOR_CMD_WRSR);
            g_nor_spi(NOR_SR_CLEAR);
            g_nor_cs(0);
            _nor_wait(NOR_MS_WRSR);
        }
        if (_nor_reg(NOR_CMD_RDSR)&NOR_SR_PROTECT) {
            return NOR_ERR_PROTECT;
        }
    }
    return NOR_OK;
}

// Reads one block (disk_blk_t).
uint8_t nor_read(uint32_t lba, uint8_t* buf) {
    uint32_t addr=(lba-NOR_LBA_FIRST)*NOR_BLOCK_SIZE;
    if ((lba<NOR_LBA_FIRST)||(addr>=NOR_SIZE)) {
        return 0;
    }
    if ((addr&~(NOR_SECTOR_SIZE-1))==g_nor_pending) {
        addr=NOR_SPARE_ADDR+(addr&(NOR_SECTOR_SIZE-1));	// its good copy
    }
    _nor_read(addr,buf,NOR_BLOCK_SIZE);
    return 1;
}

// Writes one block (disk_blk_t): in place or through the spare sector.
uint8_t nor_write(uint32_t lba, uint8_t* buf) {
    uint32_t addr=(lba-NOR_LBA_FIRST)*NOR_BLOCK_SIZE;
    if ((lba<NOR_LBA_FIRST)||(addr>=NOR_SIZE)) {
        return 0;
    }
    uint32_t sector=addr&~(NOR_SECTOR_SIZE-1);
    if (sector==NOR_SPARE_ADDR) {
        return 0;
    }

    // in place when every new byte only clears bits of the old one (not
    // for a sector whose copy back failed: its content is in the spare)
    uint8_t in_place=(sector!=g_nor_pending);
    for (uint16_t p=0;(p<NOR_BLOCK_SIZE)&&in_place;p+=NOR_PAGE_SIZE) {
        _nor_read(addr+p,g_nor_page,NOR_PAGE_SIZE);
        for (uint16_t i=0;i<NOR_PAGE_SIZE;i++) {
            if ((g_nor_page[i]&buf[p+i])!=buf[p+i]) {
                in_place=0;
                break;
            }
        }
    }
    if (in_place) {
        for (uint16_t p=0;p<NOR_BLOCK_SIZE;p+=NOR_PAGE_SIZE) {
            if (!_nor_is_erased(&buf[p])&&!_nor_program(addr+p,&buf[p])) {
                return 0;
            }
        }
        return 1;
    }

    // else through the spare sector
    if (g_nor_locked) {
        return 0;
    }
    uint16_t ofs=(uint16_t)(addr-sector);
    if ((g_nor_pending!=NOR_NONE)&&(g_nor_pending!=sector)) {
        // an earlier copy back failed: put that sector back first
        if (!_nor_erase(NOR_CMD_ERASE_4K,g_nor_pending,NOR_MS_ERASE_4K)||!_nor_copy(NOR_SPARE_ADDR,g_nor_pending,0,NULL)) {
            return 0;
        }
        g_nor_pending=NOR_NONE;
    }
    if (g_nor_pending!=sector) {
        if (!_nor_erase(NOR_CMD_ERASE_4K,NOR_SPARE_ADDR,NOR_MS_ERASE_4K)) {
            return 0;
        }
        if (!_nor_copy(sector,NOR_SPARE_ADDR,ofs,buf)) {
            return 0;
        }
        g_nor_pending=sector;				// from here the spare holds the good copy
    }
    if (!_nor_erase(NOR_CMD_ERASE_4K,sector,NOR_MS_ERASE_4K)) {
        return 0;
    }
    if (!_nor_copy(NOR_SPARE_ADDR,sector,ofs,buf)) {
        return 0;
    }
    g_nor_pending=NOR_NONE;
    return 1;
}

// Erases the 16 MB and writes the four empty directories ($E5).
uint8_t nor_format(void (*progress)()) {
    for (uint32_t a=0;a<NOR_SIZE;a+=NOR_ERASE_64K_SIZE) {
        if (!_nor_erase(NOR_CMD_ERASE_64K,a,NOR_MS_ERASE_64K)) {
            return 0;
        }
        if ((progress!=NULL)&&(((a/NOR_ERASE_64K_SIZE)%NOR_PROGRESS_BLOCKS)==NOR_PROGRESS_BLOCKS-1)) {
            progress();
        }
    }
    for (uint16_t i=0;i<NOR_PAGE_SIZE;i++) {
        g_nor_page[i]=NOR_DIR_FREE;
    }
    for (uint8_t d=0;d<NOR_DISK_COUNT;d++) {
        for (uint32_t a=0;a<NOR_DIR_SIZE;a+=NOR_PAGE_SIZE) {
            if (!_nor_program(d*NOR_DISK_SIZE+a,g_nor_page)) {
                return 0;
            }
        }
    }
    return 1;
}

// Tells whether the flash is unformatted (A:'s first directory record and the spare all $FF).
uint8_t nor_blank() {
    _nor_read(0,g_nor_page,NOR_RECORD_SIZE);
    for (uint8_t i=0;i<NOR_RECORD_SIZE;i++) {
        if (g_nor_page[i]!=NOR_ERASED) {
            return 0;
        }
    }
    // a used flash always has data in the spare (every directory change is
    // a copy): an erased A: sector 0 with a used spare is an interrupted
    // copy, not a blank flash - never invite a format then
    for (uint32_t a=NOR_SPARE_ADDR;a<NOR_SIZE;a+=NOR_PAGE_SIZE) {
        _nor_read(a,g_nor_page,NOR_PAGE_SIZE);
        if (!_nor_is_erased(g_nor_page)) {
            return 0;
        }
    }
    return 1;
}

// Locks or unlocks the copies through the spare sector.
void nor_spare_lock(uint8_t locked) {
    g_nor_locked=locked;
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Sends a one-byte command in a frame of its own.
static void _nor_cmd(uint8_t cmd) {
    g_nor_cs(1);
    g_nor_spi(cmd);
    g_nor_cs(0);
}

// Reads a one-byte register.
static uint8_t _nor_reg(uint8_t cmd) {
    g_nor_cs(1);
    g_nor_spi(cmd);
    uint8_t v=g_nor_spi(NOR_ERASED);
    g_nor_cs(0);
    return v;
}

// Selects the flash and sends a command with a 24-bit address (frame stays open).
static void _nor_addr(uint8_t cmd, uint32_t addr) {
    g_nor_cs(1);
    g_nor_spi(cmd);
    g_nor_spi((uint8_t)(addr>>16));
    g_nor_spi((uint8_t)(addr>>8));
    g_nor_spi((uint8_t)addr);
}

// Waits until the flash is not busy.
static uint8_t _nor_wait(uint16_t limit) {
    uint32_t t=g_nor_ms();
    while (_nor_reg(NOR_CMD_RDSR)&NOR_SR_BUSY) {
        if ((g_nor_ms()-t)>limit) {
            return 0;
        }
    }
    return 1;
}

// Sets the write enable latch.
static uint8_t _nor_wren() {
    _nor_cmd(NOR_CMD_WREN);
    return (_nor_reg(NOR_CMD_RDSR)&NOR_SR_WEL)!=0;
}

// Reads bytes.
static void _nor_read(uint32_t addr, uint8_t* dst, uint16_t n) {
    _nor_addr(NOR_CMD_READ,addr);
    for (uint16_t i=0;i<n;i++) {
        dst[i]=g_nor_spi(NOR_ERASED);
    }
    g_nor_cs(0);
}

// Programs one page and reads it back.
static uint8_t _nor_program(uint32_t addr, const uint8_t* src) {
    if (!_nor_wren()) {
        return 0;
    }
    _nor_addr(NOR_CMD_PROGRAM,addr);
    for (uint16_t i=0;i<NOR_PAGE_SIZE;i++) {
        g_nor_spi(src[i]);
    }
    g_nor_cs(0);
    if (!_nor_wait(NOR_MS_PROGRAM)) {
        return 0;
    }
    // read back: a protected area, a missed erase or a bad bit shows here
    uint8_t same=1;
    _nor_addr(NOR_CMD_READ,addr);
    for (uint16_t i=0;i<NOR_PAGE_SIZE;i++) {
        same&=(g_nor_spi(NOR_ERASED)==src[i]);
    }
    g_nor_cs(0);
    return same;
}

// Erases a sector or a 64 KB block.
static uint8_t _nor_erase(uint8_t cmd, uint32_t addr, uint16_t limit) {
    if (!_nor_wren()) {
        return 0;
    }
    _nor_addr(cmd,addr);
    g_nor_cs(0);
    return _nor_wait(limit);
}

// Tells whether a page buffer holds only erased bytes.
static uint8_t _nor_is_erased(const uint8_t* p) {
    for (uint16_t i=0;i<NOR_PAGE_SIZE;i++) {
        if (p[i]!=NOR_ERASED) {
            return 0;
        }
    }
    return 1;
}

// Copies a sector page by page, two pages taken from new data.
static uint8_t _nor_copy(uint32_t from, uint32_t to, uint16_t ofs, const uint8_t* buf) {
    for (uint16_t p=0;p<NOR_SECTOR_SIZE;p+=NOR_PAGE_SIZE) {
        const uint8_t* src=g_nor_page;
        if ((buf!=NULL)&&(p>=ofs)&&(p<ofs+NOR_BLOCK_SIZE)) {
            src=&buf[p-ofs];
        } else {
            _nor_read(from+p,g_nor_page,NOR_PAGE_SIZE);
        }
        if (!_nor_is_erased(src)&&!_nor_program(to+p,src)) {
            return 0;
        }
    }
    return 1;
}
