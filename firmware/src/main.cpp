// #######################################################################
// ###                                                                 ###
// ###                           Z80M - Main                           ###
// ###                                                                 ###
// #######################################################################
// Boot flow:
//
//   1. config from EEPROM (invalid -> 9600), USART at that rate, banner
//   2. expanders, Z80 into RESET; red LED flashes once
//   3. inside the ESC window (at least 2 s): SRAM test, activity LED on;
//      ESC aborts the test and opens the setup, M asks for the monitor
//   4. one result line; on a hardware error the Z80 is not started
//   5. SD card and disk images A:-D: (one result line, a missing card
//      only means no disks); XR.COM and XS.COM onto A: if I was chosen
//      in the setup
//   6. CP/M (or the monitor after M) loaded with the Z80 in RESET, Z80
//      released, I/O requests served until it halts (then the watchdog
//      restarts the board)
#include "core.h"
#include "config.h"
#include "cpmpatch.h"
#include "props.h"
#include "uart.h"
#include "setup.h"
#include "port.h"
#include "mem.h"
#include "ramtest.h"
#include "bus.h"
#include "sd.h"
#include "fat.h"
#include "disk.h"
#include "nor.h"
#include "ser.h"
#include "pins.h"
#include "cpmfile.h"
#include "xr_bin.h"
#include "xs_bin.h"

#include <avr/io.h>
#include <avr/eeprom.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Boot ===
#define MAIN_ESC_WINDOW_MS      2000		// window for ESC after the banner
#define MAIN_RED_FLASH_MS       200			// red LED at every start
#define MAIN_RAMTEST_STEP       256			// bytes between two ESC polls

// === Results of _main_ramtest() ===
#define MAIN_RAM_OK             0			// test passed
#define MAIN_RAM_ERROR          1			// test found a fault
#define MAIN_RAM_ABORTED        2			// ESC came first

// === SD ===
#define MAIN_BLOCKS_PER_MB      2048UL		// 512-byte blocks per MB
#define MAIN_BYTES_PER_MB       0x100000UL	// bytes per MB

// === NOR flash ===
#define MAIN_NOR_SPARE_DISK     3			// D: holds the spare sector
#define MAIN_NOR_SPARE_USER     0x1F		// user of its entry (no CCP command sees it)
#define MAIN_NOR_SPARE_BLOCK    (CPMFILE_BLOCK_COUNT-1)	// the last block = the last sector
static_assert(NOR_DISK_SIZE==(uint32_t)CPMFILE_BLOCK_COUNT*NOR_SPARE_SIZE,"a CP/M block is a flash sector");
static_assert(NOR_SPARE_ADDR==(uint32_t)MAIN_NOR_SPARE_DISK*NOR_DISK_SIZE+(uint32_t)MAIN_NOR_SPARE_BLOCK*NOR_SPARE_SIZE,"the spare entry holds the spare sector");
#define MAIN_NOR_ID_HI_SHIFT    16			// JEDEC ID: manufacturer byte above bits 0-15
#define MAIN_NOR_ID_HI_DIGITS   2			// hex digits of the manufacturer
#define MAIN_NOR_ID_LO_DIGITS   4			// hex digits of type and capacity
#define MAIN_NOR_MB             (NOR_SIZE/MAIN_BYTES_PER_MB)	// for the start line

// === Keys in the boot window ===
#define MAIN_KEY_MONITOR        'M'			// start the monitor instead of CP/M
#define MAIN_KEY_MONITOR_LOWER  'm'			// the same in lower case

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_main_monitor;				// M came in the boot window

/************************************************************************/
/* Data                                                                 */
/************************************************************************/
// names of the failed init steps, by SD_ERR_* from SD_ERR_CMD8 on
static const char MAIN_SD_CMD8[] PROGMEM = "CMD8";
static const char MAIN_SD_ACMD41[] PROGMEM = "ACMD41";
static const char MAIN_SD_SDSC[] PROGMEM = "SDSC card";
static const char MAIN_SD_CSD[] PROGMEM = "CSD";
static const char* const MAIN_SD_STEP[] PROGMEM = {
    MAIN_SD_CMD8,
    MAIN_SD_ACMD41,
    MAIN_SD_SDSC,
    MAIN_SD_CSD
};

// names of the programs installed on A: (directory form, 8 + 3); in SRAM
// on purpose, not PROGMEM: cpmfile_put() compares them with plain reads
static const char MAIN_NAME_XR[CPMFILE_NAME_LEN+1] = "XR      COM";
static const char MAIN_NAME_XS[CPMFILE_NAME_LEN+1] = "XS      COM";
static const char MAIN_NAME_SPARE[CPMFILE_NAME_LEN+1] = "$SPARE  SYS";	// NOR flash spare on D:

// reasons of a failed flash start, by NOR_ERR_* from NOR_ERR_ID on
static const char MAIN_NOR_ID[] PROGMEM = "no JEDEC ID - check the setup";
static const char MAIN_NOR_MODE[] PROGMEM = "stuck in 4-byte mode";
static const char MAIN_NOR_PROTECT[] PROGMEM = "write protected";
static const char* const MAIN_NOR_ERR[] PROGMEM = {
    MAIN_NOR_ID,
    MAIN_NOR_MODE,
    MAIN_NOR_PROTECT
};

// reasons of a failed install, by CPMFILE_ERR_* from CPMFILE_ERR_DIR on
static const char MAIN_CPMFILE_DIR[] PROGMEM = "directory full";
static const char MAIN_CPMFILE_FULL[] PROGMEM = "disk full";
static const char MAIN_CPMFILE_DISK[] PROGMEM = "disk error";
static const char* const MAIN_CPMFILE_ERR[] PROGMEM = {
    MAIN_CPMFILE_DIR,
    MAIN_CPMFILE_FULL,
    MAIN_CPMFILE_DISK
};

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Entry point: boot flow, then the Z80 runs.
 *
 * @return Never returns.
 */
int main();

/**
 * Prints the banner with the active rate.
 *
 * @param cfg (I) Active settings.
 */
static void _main_banner(const config_t* cfg);

/**
 * Takes every byte waiting in the RX ring and tells whether ESC was one;
 * remembers an M in g_main_monitor.
 *
 * @return 1 if ESC was received.
 */
static uint8_t _main_esc_pending();

/**
 * Waits for ESC until the window that began at start is over.
 *
 * @param start (I) core_millis() when the window began.
 * @param ms (I) Length of the window.
 * @return 1 if ESC came in time.
 */
static uint8_t _main_wait_esc(uint32_t start, uint16_t ms);

/**
 * Prints the error line of port_init() and lights the red LED if it can.
 *
 * @param err (I) PORT_ERR_*.
 */
static void _main_port_error(uint8_t err);

/**
 * Runs the SRAM test, polls ESC between the steps, prints the result line.
 *
 * @return MAIN_RAM_OK, MAIN_RAM_ERROR or MAIN_RAM_ABORTED.
 */
static uint8_t _main_ramtest();

/**
 * Brings up the SD card and the disk layer, prints the result.
 *
 * Without a card, or on any card or FAT error, all disks stay absent.
 *
 * @return 1 if disk A: is there (CP/M can start).
 */
static uint8_t _main_sd();

/**
 * Installs XR.COM and XS.COM from the flash on A:, prints the result.
 *
 * @param disk_a (I) 1 if disk A: is there.
 */
static void _main_install(uint8_t disk_a);

/**
 * Copy hook of cpmfile_put() for data in the flash.
 *
 * @param dst (O) Destination in SRAM.
 * @param src (I) Source in the flash.
 * @param n (I) Bytes.
 */
static void _main_copy_P(uint8_t* dst, const uint8_t* src, uint8_t n);

/**
 * Brings up the NOR flash and the disk layer, formats it if asked, puts
 * the spare entry on D:, prints the result.
 *
 * @param choices (IO) Setup choices; a successful format adds SETUP_INSTALL.
 * @return 1 if disk A: is there (CP/M can start).
 */
static uint8_t _main_nor(uint8_t* choices);

/**
 * SPI hook of nor: one byte at the expanders' clock (F_CPU/2).
 *
 * @param b (I) Byte out.
 * @return Byte in.
 */
static uint8_t _main_nor_spi(uint8_t b);

/**
 * Chip select hook of nor (JP4, PB1).
 *
 * @param on (I) 1 = select.
 */
static void _main_nor_cs(uint8_t on);

/**
 * Progress hook of nor_format(): a dot.
 */
static void _main_nor_dot();

/**
 * Sets up the soft serial on JP5 as the setup says (TXD driven only when on).
 *
 * @param on (I) CONFIG_SERIAL_ON or CONFIG_SERIAL_OFF.
 */
static void _main_ser(uint8_t on);

/**
 * Receive pin hook of ser (JP5.3).
 *
 * @return 1 = high.
 */
static uint8_t _main_ser_rx();

/**
 * Send pin hook of ser (JP5.2).
 *
 * @param level (I) 1 = high.
 */
static void _main_ser_tx(uint8_t level);

/**
 * Time hook of ser: Timer1's count.
 *
 * @return 0 .. SER_COUNTS_PER_MS-1.
 */
static uint16_t _main_ser_now();

/**
 * Prints the name of an image, e.g. "CPMB.DSK".
 *
 * @param i (I) Image 0..FAT_IMAGES-1.
 */
static void _main_image_name(uint8_t i);

/**
 * Sends CR LF.
 */
static void _main_crlf();

/**
 * Hook of the property store: reads EEPROM bytes.
 *
 * @param addr (I) EEPROM address.
 * @param buf (O) len bytes.
 * @param len (I) Bytes.
 */
static void _main_ee_read(uint16_t addr, uint8_t* buf, uint8_t len);

/**
 * Hook of the property store: writes the EEPROM bytes that differ.
 *
 * @param addr (I) EEPROM address.
 * @param buf (I) len bytes.
 * @param len (I) Bytes.
 */
static void _main_ee_write(uint16_t addr, const uint8_t* buf, uint8_t len);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Entry point: boot flow, then the Z80 runs.
int main() {
    config_t cfg;
    config_load(&cfg);
    props_init(_main_ee_read,_main_ee_write);	// setup and $1A reach the slots
    core_init();
    uart_init(cfg.baud);
    sei();

    _main_banner(&cfg);
    uint32_t window=core_millis();
    uint8_t esc=0;
    uint8_t ram=MAIN_RAM_ERROR;
    uint8_t choices=0;

    uint8_t err=port_init();
    if (err!=PORT_OK) {
        _main_port_error(err);
    } else {
        port_led_error(1);
        core_delay_ms(MAIN_RED_FLASH_MS);
        port_led_error(0);
        ram=_main_ramtest();
        esc=(ram==MAIN_RAM_ABORTED);
    }
    if (!esc) {
        esc=_main_wait_esc(window,MAIN_ESC_WINDOW_MS);
    }
    if (esc) {
        choices=setup_run(&cfg);
        config_load(&cfg);					// a saved medium counts at this boot
        if (ram==MAIN_RAM_ABORTED) {
            uart_puts_P(PSTR("SRAM test skipped\r\n"));
        }
    }

    if ((err!=PORT_OK)||(ram==MAIN_RAM_ERROR)) {
        uart_puts_P(PSTR("Z80 not started\r\n"));
        for (;;) {
        }
    }
    uint8_t disk_a;
    if (cfg.medium==CONFIG_MEDIUM_NOR) {
        disk_a=_main_nor(&choices);
    } else {
        if (choices&SETUP_FORMAT) {
            uart_puts_P(PSTR("Format skipped: medium is SD card\r\n"));
        }
        disk_a=_main_sd();
    }
    if (choices&SETUP_INSTALL) {
        _main_install(disk_a);
    }
    if (!disk_a&&!g_main_monitor) {
        // CP/M without A: would end in "Bdos Err On A: Select" for good
        uart_puts_P(PSTR("No disk A: - monitor started"));
        _main_crlf();
        g_main_monitor=1;
    }
    _main_ser(cfg.serial);
    cpmpatch_init(cfg.dircols,cfg.console7);	// DIR names, console bits into CP/M
    if (g_main_monitor) {
        bus_load_monitor();
    } else {
        bus_load_cpm();
    }
    bus_run();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Prints the banner.
static void _main_banner(const config_t* cfg) {
    uart_puts_P(PSTR("\r\nZ80M v1.0 (c) 2026 Mario Latzig  -  "));
    uart_puts_P(uart_rate_name_P(cfg->baud));
    uart_puts_P(PSTR(" baud  -  press ESC for setup, M for monitor\r\n"));
}

// Takes every byte waiting in the RX ring and tells whether ESC was one; remembers an M in g_main_monitor.
static uint8_t _main_esc_pending() {
    uint8_t esc=0;
    int16_t c;
    while ((c=uart_read())>=0) {
        if (c==CORE_CHR_ESC) {
            esc=1;
        }
        if ((c==MAIN_KEY_MONITOR)||(c==MAIN_KEY_MONITOR_LOWER)) {
            g_main_monitor=1;
        }
    }
    return esc;
}

// Waits for ESC until the window that began at start is over.
static uint8_t _main_wait_esc(uint32_t start, uint16_t ms) {
    while ((core_millis()-start)<ms) {
        if (_main_esc_pending()) {
            return 1;
        }
    }
    return 0;
}

// Prints the error line of port_init().
static void _main_port_error(uint8_t err) {
    if (err!=PORT_ERR_DEV1) {
        port_led_error(1);					// expander 1 works, so the LED does
    }
    if (err==PORT_ERR_HALT) {
        uart_puts_P(PSTR("Z80 HALT stuck low"));
    } else {
        uart_puts_P(PSTR("Port expander "));
        uart_put_dec(err-PORT_ERR_DEV0);
        uart_puts_P(PSTR(" not responding"));
    }
    _main_crlf();
}

// Runs the SRAM test.
static uint8_t _main_ramtest() {
    ramtest_t t;
    uint8_t r=RAMTEST_RUNNING;
    uint8_t aborted=0;
    uint32_t start=core_millis();

    mem_enable(1);
    port_led_activity(1);
    ramtest_begin(&t,mem_set,mem_xchg);
    while (r==RAMTEST_RUNNING) {
        r=ramtest_step(&t,MAIN_RAMTEST_STEP);
        if (_main_esc_pending()) {
            aborted=1;
            break;
        }
    }
    mem_enable(0);
    port_led_activity(0);
    if (aborted) {
        return MAIN_RAM_ABORTED;
    }

    uint8_t result=MAIN_RAM_ERROR;
    if (r==RAMTEST_OK) {
        result=MAIN_RAM_OK;
        uart_puts_P(PSTR("SRAM 64K ok ("));
        uart_put_dec(core_millis()-start);
        uart_puts_P(PSTR(" ms)"));
    } else {
        port_led_error(1);
        uart_puts_P(PSTR("SRAM error at $"));
        uart_put_hex(t.err_addr,4);
        uart_puts_P(PSTR(": wrote $"));
        uart_put_hex(t.err_wrote,2);
        uart_puts_P(PSTR(", read $"));
        uart_put_hex(t.err_read,2);
    }
    _main_crlf();
    return result;
}

// Brings up the SD card and the disk layer, prints the result.
static uint8_t _main_sd() {
    uint32_t start[FAT_IMAGES];
    uint8_t state[FAT_IMAGES];
    uint32_t blocks;
    for (uint8_t i=0;i<FAT_IMAGES;i++) {
        start[i]=0;
        state[i]=FAT_IMG_MISSING;
    }

    uint8_t e=sd_init(&blocks);
    if (e==SD_ERR_NOCARD) {
        uart_puts_P(PSTR("SD: no card"));
    } else if (e!=SD_OK) {
        uart_puts_P(PSTR("SD: init failed ("));
        uart_puts_P((const char*)pgm_read_ptr(&MAIN_SD_STEP[e-SD_ERR_CMD8]));
        uart_putc(')');
    } else {
        uart_puts_P(PSTR("SD "));
        uart_put_dec(blocks/MAIN_BLOCKS_PER_MB);
        uart_puts_P(PSTR(" MB"));
        uint8_t f=fat_find(sd_read,disk_buffer(),start,state);
        if (f!=FAT_OK) {
            for (uint8_t i=0;i<FAT_IMAGES;i++) {
                start[i]=0;					// a half-read card gives no disk
            }
        }
        if (f==FAT_ERR_READ) {
            uart_puts_P(PSTR(", read error"));
        } else if (f==FAT_ERR_NOFAT) {
            uart_puts_P(PSTR(", no FAT32"));
        } else {
            uart_puts_P(PSTR(", disks"));
            for (uint8_t i=0;i<FAT_IMAGES;i++) {
                uart_putc(' ');
                uart_putc((state[i]==FAT_IMG_OK)?(uint8_t)('A'+i):(uint8_t)'-');
            }
            for (uint8_t i=0;i<FAT_IMAGES;i++) {
                if ((state[i]==FAT_IMG_SIZE)||(state[i]==FAT_IMG_FRAGMENTED)) {
                    _main_crlf();
                    _main_image_name(i);
                    uart_puts_P((state[i]==FAT_IMG_SIZE)?PSTR(": wrong size"):PSTR(": fragmented"));
                }
            }
        }
    }
    _main_crlf();
    disk_init(sd_read,sd_write,start);
    return (uint8_t)(start[0]!=0);
}

// Installs XR.COM and XS.COM from the flash on A:, prints the result.
static void _main_install(uint8_t disk_a) {
    if (!disk_a) {
        uart_puts_P(PSTR("No disk A: - XR/XS not installed"));
        _main_crlf();
        return;
    }
    uint8_t r=cpmfile_put(0,MAIN_NAME_XR,XR_COM,XR_COM_SIZE,_main_copy_P);
    if (r!=CPMFILE_OK) {
        uart_puts_P(PSTR("XR.COM, XS.COM not installed ("));
    } else {
        r=cpmfile_put(0,MAIN_NAME_XS,XS_COM,XS_COM_SIZE,_main_copy_P);
        if (r!=CPMFILE_OK) {
            uart_puts_P(PSTR("XR.COM installed, XS.COM not ("));
        }
    }
    if (r==CPMFILE_OK) {
        uart_puts_P(PSTR("XR.COM, XS.COM installed on A:"));
    } else {
        uart_puts_P((const char*)pgm_read_ptr(&MAIN_CPMFILE_ERR[r-CPMFILE_ERR_DIR]));
        uart_putc(')');
    }
    _main_crlf();
}

// Copy hook of cpmfile_put() for data in the flash.
static void _main_copy_P(uint8_t* dst, const uint8_t* src, uint8_t n) {
    memcpy_P(dst,src,n);
}

// Brings up the NOR flash and the disk layer, formats it if asked, puts the spare entry on D:, prints the result.
static uint8_t _main_nor(uint8_t* choices) {
    uint32_t start[DISK_COUNT];
    for (uint8_t i=0;i<DISK_COUNT;i++) {
        start[i]=0;
    }
    uint32_t id;
    uint8_t e=nor_init(_main_nor_spi,_main_nor_cs,core_millis,&id);
    uart_puts_P(PSTR("Flash "));
    uart_put_hex((uint16_t)(id>>MAIN_NOR_ID_HI_SHIFT),MAIN_NOR_ID_HI_DIGITS);
    uart_put_hex((uint16_t)id,MAIN_NOR_ID_LO_DIGITS);
    if (e!=NOR_OK) {
        uart_puts_P(PSTR(": "));
        uart_puts_P((const char*)pgm_read_ptr(&MAIN_NOR_ERR[e-NOR_ERR_ID]));
        _main_crlf();
        disk_init(nor_read,nor_write,start);
        return 0;
    }
    uart_puts_P(PSTR(", "));
    uart_put_dec(MAIN_NOR_MB);
    uart_puts_P(PSTR(" MB"));
    if (*choices&SETUP_FORMAT) {
        uart_puts_P(PSTR(", formatting"));
        if (nor_format(_main_nor_dot)) {
            uart_puts_P(PSTR(" done"));
            *choices|=SETUP_INSTALL;
        } else {
            uart_puts_P(PSTR(" failed"));
        }
    }
    if (nor_blank()) {
        uart_puts_P(PSTR(", not formatted - use F in the setup"));
        _main_crlf();
        disk_init(nor_read,nor_write,start);
        return 0;
    }
    for (uint8_t i=0;i<DISK_COUNT;i++) {
        start[i]=NOR_LBA_FIRST+i*NOR_DISK_BLOCKS;
    }
    disk_init(nor_read,nor_write,start);
    uart_puts_P(PSTR(", disks A B C D"));
    uint8_t r=cpmfile_reserve(MAIN_NOR_SPARE_DISK,MAIN_NOR_SPARE_USER,MAIN_NAME_SPARE,MAIN_NOR_SPARE_BLOCK);
    if (r!=CPMFILE_OK) {
        nor_spare_lock(1);
        _main_crlf();
        uart_puts_P((r==CPMFILE_ERR_FULL)?PSTR("Flash: D: spare block in use"):PSTR("Flash: no spare entry on D:"));
        uart_puts_P(PSTR(" - copies disabled"));
    }
    _main_crlf();
    return 1;
}

// SPI hook of nor: one byte at the expanders' clock (F_CPU/2).
static uint8_t _main_nor_spi(uint8_t b) {
    SPDR=b;
    while (!(SPSR&(1<<SPIF))) {
    }
    return SPDR;
}

// Chip select hook of nor (JP4, PB1).
static void _main_nor_cs(uint8_t on) {
    if (on) {
        CS_SD();
    } else {
        CS_NONE();
    }
}

// Progress hook of nor_format(): a dot.
static void _main_nor_dot() {
    uart_putc('.');
}

// Sets up the soft serial on JP5 as the setup says (TXD driven only when on).
static void _main_ser(uint8_t on) {
    if (on==CONFIG_SERIAL_ON) {
        port_jp5_write(PORT_JP5_TXD);		// idle high before it drives
        port_jp5_dir((uint8_t)~PORT_JP5_TXD);
    }
    ser_init(on==CONFIG_SERIAL_ON,_main_ser_rx,_main_ser_tx,_main_ser_now,core_millis);
}

// Receive pin hook of ser (JP5.3).
static uint8_t _main_ser_rx() {
    return (port_jp5_read()&PORT_JP5_RXD)!=0;
}

// Send pin hook of ser (JP5.2).
static void _main_ser_tx(uint8_t level) {
    port_jp5_write(level?PORT_JP5_TXD:0);
}

// Time hook of ser: Timer1's count.
static uint16_t _main_ser_now() {
    return TCNT1;
}

// Prints the name of an image, e.g. "CPMB.DSK".
static void _main_image_name(uint8_t i) {
    uart_puts_P(PSTR("CPM"));
    uart_putc((uint8_t)('A'+i));
    uart_puts_P(PSTR(".DSK"));
}

// Sends CR LF.
static void _main_crlf() {
    uart_putc(CORE_CHR_CR);
    uart_putc(CORE_CHR_LF);
}

// Hook of the property store: reads EEPROM bytes.
static void _main_ee_read(uint16_t addr, uint8_t* buf, uint8_t len) {
    eeprom_read_block(buf,(const void*)addr,len);
}

// Hook of the property store: writes the EEPROM bytes that differ.
static void _main_ee_write(uint16_t addr, const uint8_t* buf, uint8_t len) {
    eeprom_update_block(buf,(void*)addr,len);
}
