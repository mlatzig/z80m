// #######################################################################
// ###                                                                 ###
// ###                   Config Block (EEPROM 0..31)                   ###
// ###                                                                 ###
// #######################################################################
#include "config.h"

#include <string.h>

#ifdef __AVR__
#include <avr/eeprom.h>
#include <util/crc16.h>
#endif

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Layout offsets ===
#define CONFIG_OFS_MAGIC       0
#define CONFIG_OFS_VERSION     2
#define CONFIG_OFS_BAUD        3
#define CONFIG_OFS_MEDIUM      4			// was reserved (0) - old blocks give SD
#define CONFIG_OFS_SERIAL      5			// was reserved (0) - old blocks give off
#define CONFIG_OFS_DIRCOLS     6			// was reserved (0) - old blocks give 4 names
#define CONFIG_OFS_CONSOLE7    7			// was reserved (0) - old blocks give 8 bit
#define CONFIG_OFS_CRC         (CONFIG_SIZE-2)

// === Magic ===
#define CONFIG_MAGIC_0         'M'
#define CONFIG_MAGIC_1         'L'

// === CRC / EEPROM ===
#define CONFIG_CRC_INIT        0xFFFF
#define CONFIG_EEPROM_ADDR     0

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * One CRC step. On the AVR the avr-libc inline assembler, on the host the
 * C equivalent documented by avr-libc for _crc_ccitt_update.
 *
 * @param crc (I) Current CRC.
 * @param data (I) Next byte.
 * @return New CRC.
 */
static inline uint16_t _config_crc_update(uint16_t crc, uint8_t data);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Calculates the block CRC.
uint16_t config_crc(const uint8_t* data, uint8_t len) {
    uint16_t crc=CONFIG_CRC_INIT;
    while (len--) {
        crc=_config_crc_update(crc,*data++);
    }
    return crc;
}

// Sets the factory defaults.
void config_defaults(config_t* cfg) {
    cfg->baud=CONFIG_BAUD_9600;
    cfg->medium=CONFIG_MEDIUM_SD;
    cfg->serial=CONFIG_SERIAL_OFF;
    cfg->dircols=CONFIG_DIRCOLS_4;
    cfg->console7=CONFIG_CONSOLE_8BIT;
}

// Decodes a block.
uint8_t config_decode(const uint8_t* block, config_t* cfg) {
    config_defaults(cfg);
    if (block[CONFIG_OFS_MAGIC]!=CONFIG_MAGIC_0 || block[CONFIG_OFS_MAGIC+1]!=CONFIG_MAGIC_1) {
        return 0;
    }
    if (block[CONFIG_OFS_VERSION]!=CONFIG_VERSION) {
        return 0;
    }
    uint16_t crc=(uint16_t)block[CONFIG_OFS_CRC]|((uint16_t)block[CONFIG_OFS_CRC+1]<<8);
    if (crc!=config_crc(block,CONFIG_OFS_CRC)) {
        return 0;
    }
    if ((block[CONFIG_OFS_BAUD]>=CONFIG_BAUD_COUNT)||(block[CONFIG_OFS_MEDIUM]>=CONFIG_MEDIUM_COUNT)||(block[CONFIG_OFS_SERIAL]>=CONFIG_SERIAL_COUNT)) {
        return 0;
    }
    if ((block[CONFIG_OFS_DIRCOLS]>=CONFIG_DIRCOLS_COUNT)||(block[CONFIG_OFS_CONSOLE7]>=CONFIG_CONSOLE_COUNT)) {
        return 0;
    }
    cfg->baud=block[CONFIG_OFS_BAUD];
    cfg->medium=block[CONFIG_OFS_MEDIUM];
    cfg->serial=block[CONFIG_OFS_SERIAL];
    cfg->dircols=block[CONFIG_OFS_DIRCOLS];
    cfg->console7=block[CONFIG_OFS_CONSOLE7];
    return 1;
}

// Encodes the settings into a complete block.
void config_encode(const config_t* cfg, uint8_t* block) {
    memset(block,0,CONFIG_SIZE);
    block[CONFIG_OFS_MAGIC]=CONFIG_MAGIC_0;
    block[CONFIG_OFS_MAGIC+1]=CONFIG_MAGIC_1;
    block[CONFIG_OFS_VERSION]=CONFIG_VERSION;
    block[CONFIG_OFS_BAUD]=cfg->baud;
    block[CONFIG_OFS_MEDIUM]=cfg->medium;
    block[CONFIG_OFS_SERIAL]=cfg->serial;
    block[CONFIG_OFS_DIRCOLS]=cfg->dircols;
    block[CONFIG_OFS_CONSOLE7]=cfg->console7;
    uint16_t crc=config_crc(block,CONFIG_OFS_CRC);
    block[CONFIG_OFS_CRC]=(uint8_t)crc;
    block[CONFIG_OFS_CRC+1]=(uint8_t)(crc>>8);
}

#ifdef __AVR__
// Reads the block from EEPROM and decodes it.
uint8_t config_load(config_t* cfg) {
    uint8_t block[CONFIG_SIZE];
    eeprom_read_block(block,(const void*)CONFIG_EEPROM_ADDR,CONFIG_SIZE);
    return config_decode(block,cfg);
}

// Encodes and writes the block to EEPROM.
void config_save(const config_t* cfg) {
    uint8_t block[CONFIG_SIZE];
    config_encode(cfg,block);
    eeprom_update_block(block,(void*)CONFIG_EEPROM_ADDR,CONFIG_SIZE);
}
#endif

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// One CRC step.
static inline uint16_t _config_crc_update(uint16_t crc, uint8_t data) {
#ifdef __AVR__
    return _crc_ccitt_update(crc,data);
#else
    data^=(uint8_t)crc;
    data^=(uint8_t)(data<<4);
    return (uint16_t)(((((uint16_t)data<<8)|(crc>>8))^(uint8_t)(data>>4))^((uint16_t)data<<3));
#endif
}
