// #######################################################################
// ###                                                                 ###
// ###             SD Card over SPI (SDHC/SDXC, CS = PB1)              ###
// ###                                                                 ###
// #######################################################################
#include "sd.h"
#include "core.h"
#include "pins.h"
#include "port.h"

#include <avr/io.h>
#include <util/crc16.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === SPI clocks (F_CPU 20 MHz) ===
// F_CPU/128 = 156 kHz for the init; F_CPU/16 = 1.25 MHz for data (MISO of
// the bench module runs through 2.2 kOhm, measured clean up to there)
#define SD_SPCR_INIT            ((1<<SPE)|(1<<MSTR)|(1<<SPR1)|(1<<SPR0))
#define SD_SPCR_DATA            ((1<<SPE)|(1<<MSTR)|(1<<SPR0))

// === Commands ===
#define SD_CMD_GO_IDLE          0			// CMD0
#define SD_CMD_IF_COND          8			// CMD8
#define SD_CMD_SEND_CSD         9			// CMD9
#define SD_CMD_SEND_STATUS      13			// CMD13
#define SD_CMD_READ             17			// CMD17
#define SD_CMD_WRITE            24			// CMD24
#define SD_CMD_APP              55			// CMD55
#define SD_CMD_READ_OCR         58			// CMD58
#define SD_ACMD_OP_COND         41			// ACMD41

// === Command CRCs and arguments ===
#define SD_CRC_CMD0             0x95		// the two commands that need a CRC
#define SD_CRC_CMD8             0x87
#define SD_CRC_NONE             0x01		// any other (CRC off in SPI mode)
#define SD_ARG_IF_COND          0x1AAUL		// 2.7-3.6 V, check pattern AA
// host supports SDHC/SDXC
#define SD_ARG_HCS              0x40000000UL

// === Answers ===
#define SD_R1_IDLE              0x01		// in idle state
#define SD_R1_READY             0x00		// no error, not idle
#define SD_R1_NONE              0xFF		// no answer
#define SD_R7_VOLTAGE_MASK      0x0F		// R7 byte 2: accepted voltage
#define SD_R7_VOLTAGE_OK        0x01		// 2.7-3.6 V
#define SD_R7_PATTERN           0xAA		// R7 byte 3: echo of the check pattern
#define SD_TOKEN_DATA           0xFE		// start of a data block
#define SD_RESP_MASK            0x1F		// data response bits
#define SD_RESP_ACCEPTED        0x05		// data accepted
#define SD_OCR_CCS              0x40		// OCR byte 0: block addressing
#define SD_CSD_VER_MASK         0xC0		// CSD byte 0: structure version
#define SD_CSD_V2               0x40		// CSD byte 0, bits 7:6 = 01

// === Limits ===
#define SD_INIT_CLOCKS          10			// x 8 clocks with CS high (>= 74)
#define SD_ABORT_BYTES          520			// with CS low: ends a block the card was still moving
#define SD_CMD0_MS              500			// CMD0 until idle, at most this long
#define SD_R1_POLLS             16			// bytes to wait for an R1
#define SD_INIT_MS              2000		// ACMD41 gives up after this
#define SD_TOKEN_MS             200			// wait for a data token
#define SD_BUSY_MS              500			// wait for the end of a write
#define SD_READ_TRIES           3			// reads before giving up
#define SD_CSD_SIZE             16			// bytes of the CSD

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_sd_spcr;					// SPCR of the expanders, saved
static uint8_t g_sd_spsr;					// SPSR of the expanders, saved

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Starts an access: LED on, expander SPI settings saved, SD clock set.
 *
 * @param spcr (I) SD_SPCR_INIT or SD_SPCR_DATA.
 */
static void _sd_begin(uint8_t spcr);

/**
 * Ends an access: card released, expander SPI settings back, LED off.
 */
static void _sd_end();

/**
 * Exchanges one byte over SPI.
 *
 * @param b (I) Byte out.
 * @return Byte in.
 */
static uint8_t _sd_spi(uint8_t b);

/**
 * Deselects the card and gives it one clock to release MISO.
 */
static void _sd_deselect();

/**
 * Sends a command and waits for its R1; the card stays selected.
 *
 * @param cmd (I) Command index.
 * @param arg (I) Argument.
 * @param crc (I) CRC byte.
 * @return R1, or SD_R1_NONE.
 */
static uint8_t _sd_cmd(uint8_t cmd, uint32_t arg, uint8_t crc);

/**
 * Waits for a data token and reads a data block with its CRC16.
 *
 * @param buf (O) n bytes.
 * @param n (I) Length.
 * @return 1 = token found and CRC16 right.
 */
static uint8_t _sd_data(uint8_t* buf, uint16_t n);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Brings the card into SPI mode and reads its size.
uint8_t sd_init(uint32_t* blocks) {
    uint8_t r=SD_R1_NONE;
    uint8_t e=SD_OK;
    uint8_t buf[SD_CSD_SIZE];
    *blocks=0;
    _sd_begin(SD_SPCR_INIT);

    CS_NONE();
    for (uint8_t i=0;i<SD_INIT_CLOCKS;i++) {
        _sd_spi(0xFF);
    }
    // a reset of the controller may have cut a block transfer short: clock
    // it out with CS low before the card is asked for anything
    CS_SD();
    for (uint16_t i=0;i<SD_ABORT_BYTES;i++) {
        _sd_spi(0xFF);
    }
    _sd_deselect();
    uint32_t t0=core_millis();
    do {
        r=_sd_cmd(SD_CMD_GO_IDLE,0,SD_CRC_CMD0);
        _sd_deselect();
    } while ((r!=SD_R1_IDLE)&&((core_millis()-t0)<SD_CMD0_MS));
    if (r!=SD_R1_IDLE) {
        e=SD_ERR_NOCARD;
    }

    if (e==SD_OK) {
        r=_sd_cmd(SD_CMD_IF_COND,SD_ARG_IF_COND,SD_CRC_CMD8);
        uint8_t r7[4];
        for (uint8_t i=0;i<4;i++) {
            r7[i]=_sd_spi(0xFF);
        }
        _sd_deselect();
        if ((r!=SD_R1_IDLE)||((r7[2]&SD_R7_VOLTAGE_MASK)!=SD_R7_VOLTAGE_OK)||(r7[3]!=SD_R7_PATTERN)) {
            e=SD_ERR_CMD8;
        }
    }

    if (e==SD_OK) {
        t0=core_millis();
        do {
            _sd_cmd(SD_CMD_APP,0,SD_CRC_NONE);
            _sd_deselect();
            r=_sd_cmd(SD_ACMD_OP_COND,SD_ARG_HCS,SD_CRC_NONE);
            _sd_deselect();
        } while ((r!=SD_R1_READY)&&((core_millis()-t0)<SD_INIT_MS));
        if (r!=SD_R1_READY) {
            e=SD_ERR_ACMD41;
        }
    }

    if (e==SD_OK) {
        r=_sd_cmd(SD_CMD_READ_OCR,0,SD_CRC_NONE);
        uint8_t ocr=_sd_spi(0xFF);
        for (uint8_t i=1;i<4;i++) {
            _sd_spi(0xFF);
        }
        _sd_deselect();
        if ((r!=SD_R1_READY)||!(ocr&SD_OCR_CCS)) {
            e=SD_ERR_SDSC;
        }
    }

    if (e==SD_OK) {
        r=_sd_cmd(SD_CMD_SEND_CSD,0,SD_CRC_NONE);
        uint8_t ok=(r==SD_R1_READY)&&_sd_data(buf,SD_CSD_SIZE);
        _sd_deselect();
        if (!ok||((buf[0]&SD_CSD_VER_MASK)!=SD_CSD_V2)) {
            e=SD_ERR_CSD;
        } else {
            // CSD v2: C_SIZE in bits 69:48, capacity (C_SIZE+1) x 512 KB
            uint32_t csize=((uint32_t)(buf[7]&0x3F)<<16)|((uint32_t)buf[8]<<8)|buf[9];
            *blocks=(csize+1)*1024UL;
        }
    }

    _sd_end();
    return e;
}

// Reads one block (CRC16 checked, up to three tries).
uint8_t sd_read(uint32_t lba, uint8_t* buf) {
    uint8_t ok=0;
    for (uint8_t t=0;(t<SD_READ_TRIES)&&!ok;t++) {
        _sd_begin(SD_SPCR_DATA);
        ok=(_sd_cmd(SD_CMD_READ,lba,SD_CRC_NONE)==SD_R1_READY)&&_sd_data(buf,SD_BLOCK_SIZE);
        _sd_end();
    }
    return ok;
}

// Writes one block and waits until the card has stored it.
uint8_t sd_write(uint32_t lba, uint8_t* buf) {
    uint8_t ok=0;
    _sd_begin(SD_SPCR_DATA);
    if (_sd_cmd(SD_CMD_WRITE,lba,SD_CRC_NONE)==SD_R1_READY) {
        _sd_spi(0xFF);
        _sd_spi(SD_TOKEN_DATA);
        for (uint16_t i=0;i<SD_BLOCK_SIZE;i++) {
            _sd_spi(buf[i]);
        }
        _sd_spi(0xFF);						// CRC, not checked by the card
        _sd_spi(0xFF);
        if ((_sd_spi(0xFF)&SD_RESP_MASK)==SD_RESP_ACCEPTED) {
            uint32_t t0=core_millis();
            while ((_sd_spi(0xFF)==0x00)&&((core_millis()-t0)<SD_BUSY_MS)) {
            }
            ok=(_sd_spi(0xFF)!=0x00);
        }
    }
    if (ok) {
        // "accepted" only means the data arrived; CMD13 tells whether the
        // card stored it (R2: R1 and a second status byte, both zero)
        uint8_t r=_sd_cmd(SD_CMD_SEND_STATUS,0,SD_CRC_NONE);
        uint8_t r2=_sd_spi(0xFF);
        ok=(r==SD_R1_READY)&&(r2==0);
    }
    _sd_end();
    return ok;
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Starts an access: LED on, expander SPI settings saved, SD clock set.
static void _sd_begin(uint8_t spcr) {
    port_led_activity(1);
    g_sd_spcr=SPCR;
    g_sd_spsr=SPSR;
    SPCR=spcr;
    SPSR=0;
}

// Ends an access: card released, expander SPI settings back, LED off.
static void _sd_end() {
    _sd_deselect();
    SPCR=g_sd_spcr;
    SPSR=g_sd_spsr;
    port_led_activity(0);
}

// Exchanges one byte over SPI.
static uint8_t _sd_spi(uint8_t b) {
    SPDR=b;
    while (!(SPSR&(1<<SPIF))) {
    }
    return SPDR;
}

// Deselects the card and gives it one clock to release MISO.
static void _sd_deselect() {
    CS_NONE();
    _sd_spi(0xFF);
}

// Sends a command and waits for its R1; the card stays selected.
static uint8_t _sd_cmd(uint8_t cmd, uint32_t arg, uint8_t crc) {
    _sd_deselect();
    CS_SD();
    _sd_spi(0xFF);
    _sd_spi((uint8_t)(0x40|cmd));
    _sd_spi((uint8_t)(arg>>24));
    _sd_spi((uint8_t)(arg>>16));
    _sd_spi((uint8_t)(arg>>8));
    _sd_spi((uint8_t)arg);
    _sd_spi(crc);
    uint8_t r=SD_R1_NONE;
    for (uint8_t i=0;(i<SD_R1_POLLS)&&(r&0x80);i++) {
        r=_sd_spi(0xFF);
    }
    return r;
}

// Waits for a data token and reads a data block with its CRC16.
static uint8_t _sd_data(uint8_t* buf, uint16_t n) {
    uint8_t r;
    uint32_t t0=core_millis();
    while ((r=_sd_spi(0xFF))==0xFF) {
        if ((core_millis()-t0)>=SD_TOKEN_MS) {
            return 0;
        }
    }
    if (r!=SD_TOKEN_DATA) {
        return 0;
    }
    uint16_t crc=0;
    for (uint16_t i=0;i<n;i++) {
        uint8_t b=_sd_spi(0xFF);
        buf[i]=b;
        crc=_crc_xmodem_update(crc,b);
    }
    uint16_t rx=(uint16_t)(_sd_spi(0xFF)<<8);
    rx|=_sd_spi(0xFF);
    return (uint8_t)(crc==rx);
}
