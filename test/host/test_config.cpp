// #######################################################################
// ###                                                                 ###
// ###              Host Unit Tests - EEPROM Config Block              ###
// ###                                                                 ###
// #######################################################################
// Built with the PC compiler (w64devkit g++), links firmware/src/config.cpp
// without the AVR parts. Exit code = number of failed checks.
#include "config.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>

#define TEST_OFS_MEDIUM         4			// byte of the medium (reserved before, so 0 in old blocks)
#define TEST_OFS_SERIAL         5			// byte of the soft serial switch (reserved before)
#define TEST_OFS_DIRCOLS        6			// byte of the DIR names per line (reserved before)
#define TEST_OFS_CONSOLE7       7			// byte of the console 7/8 bit (reserved before)

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Runs all checks.
 *
 * @return Number of failed checks.
 */
int main();

/**
 * Writes a valid CRC behind the first 30 bytes, whatever they hold.
 *
 * @param block (IO) CONFIG_SIZE bytes; bytes 30..31 are overwritten.
 */
static void _test_seal(uint8_t* block);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Runs all checks.
int main() {
    uint8_t block[CONFIG_SIZE];
    config_t cfg;

    // 1. CRC is avr-libc's _crc_ccitt_update: reflected 0x8408, init 0xFFFF
    test_check(config_crc((const uint8_t*)"123456789",9)==0x6F91,"crc_vector");

    // 2. fresh EEPROM
    memset(block,0xFF,sizeof(block));
    cfg.baud=0x55;
    test_check(config_decode(block,&cfg)==0,"fresh_invalid");
    test_check(cfg.baud==CONFIG_BAUD_9600,"fresh_defaults");

    // 3. round trip and layout
    cfg.baud=CONFIG_BAUD_115200;
    cfg.medium=CONFIG_MEDIUM_SD;
    cfg.serial=CONFIG_SERIAL_OFF;
    memset(block,0xAA,sizeof(block));
    config_encode(&cfg,block);
    test_check(block[0]=='M' && block[1]=='L' && block[2]==CONFIG_VERSION && block[3]==CONFIG_BAUD_115200,"layout_head");
    int zero=1;
    for (int i=TEST_OFS_CONSOLE7+1;i<CONFIG_SIZE-2;i++) {
        if (block[i]!=0) zero=0;
    }
    test_check(zero,"layout_reserved_zero");
    cfg.baud=0x55;
    test_check(config_decode(block,&cfg)==1,"roundtrip_valid");
    test_check(cfg.baud==CONFIG_BAUD_115200,"roundtrip_baud");

    // 4. every single bit flip is caught
    uint8_t good[CONFIG_SIZE];
    memcpy(good,block,sizeof(good));
    int flips_caught=1;
    for (int bit=0;bit<CONFIG_SIZE*8;bit++) {
        memcpy(block,good,sizeof(block));
        block[bit/8]^=(uint8_t)(1<<(bit%8));
        cfg.baud=0x55;
        if (config_decode(block,&cfg)!=0 || cfg.baud!=CONFIG_BAUD_9600) {
            flips_caught=0;
            printf("  bit %d not caught\n",bit);
        }
    }
    test_check(flips_caught,"bitflips");

    // 5. wrong magic, valid CRC
    memcpy(block,good,sizeof(block));
    block[0]='Z';
    block[1]='8';
    _test_seal(block);
    test_check(config_decode(block,&cfg)==0 && cfg.baud==CONFIG_BAUD_9600,"wrong_magic");

    // 6. wrong version, valid CRC
    memcpy(block,good,sizeof(block));
    block[2]=CONFIG_VERSION+1;
    _test_seal(block);
    test_check(config_decode(block,&cfg)==0 && cfg.baud==CONFIG_BAUD_9600,"wrong_version");

    // 7. baud index out of range, valid CRC
    memcpy(block,good,sizeof(block));
    block[3]=CONFIG_BAUD_COUNT;
    _test_seal(block);
    test_check(config_decode(block,&cfg)==0 && cfg.baud==CONFIG_BAUD_9600,"baud_out_of_range");

    // 8. defaults
    cfg.baud=CONFIG_BAUD_115200;
    cfg.medium=CONFIG_MEDIUM_NOR;
    cfg.serial=CONFIG_SERIAL_ON;
    cfg.dircols=CONFIG_DIRCOLS_6;
    cfg.console7=CONFIG_CONSOLE_7BIT;
    config_defaults(&cfg);
    test_check(cfg.baud==CONFIG_BAUD_9600&&cfg.medium==CONFIG_MEDIUM_SD&&cfg.serial==CONFIG_SERIAL_OFF,"defaults");
    test_check(cfg.dircols==CONFIG_DIRCOLS_4&&cfg.console7==CONFIG_CONSOLE_8BIT,"defaults_dircols_console");

    // 9. medium: a block from before (byte 4 = 0) gives SD, NOR round trip, out of range
    test_check(good[TEST_OFS_MEDIUM]==0,"medium_old_block_zero");
    cfg.medium=CONFIG_MEDIUM_NOR;
    test_check(config_decode(good,&cfg)==1&&cfg.medium==CONFIG_MEDIUM_SD,"medium_old_block_sd");
    cfg.baud=CONFIG_BAUD_115200;
    cfg.medium=CONFIG_MEDIUM_NOR;
    config_encode(&cfg,block);
    cfg.medium=CONFIG_MEDIUM_SD;
    test_check(config_decode(block,&cfg)==1&&cfg.medium==CONFIG_MEDIUM_NOR&&cfg.baud==CONFIG_BAUD_115200,"medium_roundtrip");
    block[TEST_OFS_MEDIUM]=CONFIG_MEDIUM_COUNT;
    _test_seal(block);
    test_check(config_decode(block,&cfg)==0&&cfg.medium==CONFIG_MEDIUM_SD,"medium_out_of_range");

    // 10. soft serial: an old block (byte 5 = 0) gives off, on round trip, out of range
    test_check(good[TEST_OFS_SERIAL]==0,"serial_old_block_zero");
    cfg.serial=CONFIG_SERIAL_ON;
    test_check(config_decode(good,&cfg)==1&&cfg.serial==CONFIG_SERIAL_OFF,"serial_old_block_off");
    cfg.baud=CONFIG_BAUD_9600;
    cfg.medium=CONFIG_MEDIUM_NOR;
    cfg.serial=CONFIG_SERIAL_ON;
    config_encode(&cfg,block);
    cfg.serial=CONFIG_SERIAL_OFF;
    test_check(config_decode(block,&cfg)==1&&cfg.serial==CONFIG_SERIAL_ON&&cfg.medium==CONFIG_MEDIUM_NOR,"serial_roundtrip");
    block[TEST_OFS_SERIAL]=CONFIG_SERIAL_COUNT;
    _test_seal(block);
    test_check(config_decode(block,&cfg)==0&&cfg.serial==CONFIG_SERIAL_OFF,"serial_out_of_range");

    // 11. DIR names per line and console bits: an old block (bytes 6, 7 = 0) gives
    //     4 names and 8 bit, round trip, out of range
    test_check(good[TEST_OFS_DIRCOLS]==0&&good[TEST_OFS_CONSOLE7]==0,"dircols_console_old_block_zero");
    cfg.dircols=CONFIG_DIRCOLS_3;
    cfg.console7=CONFIG_CONSOLE_7BIT;
    test_check(config_decode(good,&cfg)==1&&cfg.dircols==CONFIG_DIRCOLS_4&&cfg.console7==CONFIG_CONSOLE_8BIT,"dircols_console_old_block_factory");
    cfg.dircols=CONFIG_DIRCOLS_3;
    cfg.console7=CONFIG_CONSOLE_7BIT;
    config_encode(&cfg,block);
    test_check(block[TEST_OFS_DIRCOLS]==CONFIG_DIRCOLS_3&&block[TEST_OFS_CONSOLE7]==CONFIG_CONSOLE_7BIT,"dircols_console_layout");
    cfg.dircols=CONFIG_DIRCOLS_4;
    cfg.console7=CONFIG_CONSOLE_8BIT;
    test_check(config_decode(block,&cfg)==1&&cfg.dircols==CONFIG_DIRCOLS_3&&cfg.console7==CONFIG_CONSOLE_7BIT,"dircols_console_roundtrip");
    memcpy(good,block,sizeof(good));
    block[TEST_OFS_DIRCOLS]=CONFIG_DIRCOLS_COUNT;
    _test_seal(block);
    test_check(config_decode(block,&cfg)==0&&cfg.dircols==CONFIG_DIRCOLS_4,"dircols_out_of_range");
    memcpy(block,good,sizeof(block));
    block[TEST_OFS_CONSOLE7]=CONFIG_CONSOLE_COUNT;
    _test_seal(block);
    test_check(config_decode(block,&cfg)==0&&cfg.console7==CONFIG_CONSOLE_8BIT,"console7_out_of_range");

    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Writes a valid CRC behind the first 30 bytes.
static void _test_seal(uint8_t* block) {
    uint16_t crc=config_crc(block,CONFIG_SIZE-2);
    block[CONFIG_SIZE-2]=(uint8_t)crc;
    block[CONFIG_SIZE-1]=(uint8_t)(crc>>8);
}
