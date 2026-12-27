// #######################################################################
// ###                                                                 ###
// ###                    Setup Menu (BIOS Setup)                      ###
// ###                                                                 ###
// #######################################################################
#include "setup.h"
#include "core.h"
#include "cpmpatch.h"
#include "props.h"
#include "uart.h"

#include <avr/pgmspace.h>
#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
#define SETUP_FF_PAUSE_MS      50			// after FF (320x256 panel needs ~31 ms)
#define SETUP_MSG_MS           1500			// a short message stays this long
#define SETUP_KEY_YES          'Y'			// answer to a question (upper-cased key)
#define SETUP_LINE_MAX         (PROPS_KEY_LEN+1+PROPS_VALUE_LEN)	// NAME=VALUE at most
#define SETUP_DOTS_END         32			// label + blank + dots; the longest label (29) gets 2 dots

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Clears the screen and draws the menu.
 *
 * @param cfg (I) The settings being edited.
 * @param choices (I) SETUP_INSTALL, SETUP_FORMAT.
 */
static void _setup_draw(const config_t* cfg, uint8_t choices);

/**
 * Prints "yes" or "no".
 *
 * @param on (I) Non-zero for yes.
 */
static void _setup_yes_no(uint8_t on);

/**
 * Starts a menu line: CR LF, the key, the label and dots up to
 * SETUP_DOTS_END, a blank; the value follows in one column.
 *
 * @param key (I) The key of the line.
 * @param label (I) Label in flash.
 */
static void _setup_item(char key, const char* label);

/**
 * Waits for one key.
 *
 * @return The key, upper case for letters.
 */
static uint8_t _setup_key();

/**
 * Upper-cases a letter.
 *
 * @param c (I) Character.
 * @return A-Z for a-z, else c.
 */
static uint8_t _setup_upper(uint8_t c);

/**
 * Runs the properties page until an empty line.
 */
static void _setup_props();

/**
 * Reads one NAME=VALUE line; letters before the '=' are upper-cased.
 *
 * @param line (O) SETUP_LINE_MAX+1 bytes, NUL terminated.
 * @return Number of characters (0 = empty line).
 */
static uint8_t _setup_line(char* line);

/**
 * Prints the message of a props_assign() error and waits a moment.
 *
 * @param err (I) PROPS_ERR_*.
 */
static void _setup_props_error(uint8_t err);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Runs the setup menu until S or Q.
uint8_t setup_run(const config_t* active) {
    config_t copy=*active;
    uint8_t choices=0;
    for (;;) {
        _setup_draw(&copy,choices);
        uint8_t key=_setup_key();
        switch (key) {
        case '1':
            copy.baud=(copy.baud==CONFIG_BAUD_9600)?CONFIG_BAUD_115200:CONFIG_BAUD_9600;
            break;
        case '2':
            copy.medium=(copy.medium==CONFIG_MEDIUM_SD)?CONFIG_MEDIUM_NOR:CONFIG_MEDIUM_SD;
            break;
        case '3':
            copy.serial=(copy.serial==CONFIG_SERIAL_OFF)?CONFIG_SERIAL_ON:CONFIG_SERIAL_OFF;
            break;
        case '4':
            copy.dircols=(uint8_t)((copy.dircols+1)%CONFIG_DIRCOLS_COUNT);	// 4 5 6 3 4
            break;
        case '5':
            copy.console7=(copy.console7==CONFIG_CONSOLE_8BIT)?CONFIG_CONSOLE_7BIT:CONFIG_CONSOLE_8BIT;
            break;
        case '6':
            _setup_props();
            break;
        case 'I':
            choices^=SETUP_INSTALL;
            break;
        case 'F':
            if (choices&SETUP_FORMAT) {
                choices&=(uint8_t)~SETUP_FORMAT;
            } else if (copy.medium!=CONFIG_MEDIUM_NOR) {
                uart_puts_P(PSTR("F\r\n\r\nMedium is SD card - choose NOR flash with 2 first."));
                core_delay_ms(SETUP_MSG_MS);
            } else {
                uart_puts_P(PSTR("F\r\n\r\nFormat NOR flash - all data is lost (Y/N)? "));
                if (_setup_key()==SETUP_KEY_YES) {
                    choices|=SETUP_FORMAT;
                }
            }
            break;
        case 'D':
            config_defaults(&copy);
            break;
        case 'S':
            config_save(&copy);
            uart_puts_P(PSTR("S\r\n\r\nSaved. Baud rate "));
            uart_puts_P(uart_rate_name_P(copy.baud));
            uart_puts_P(PSTR(" takes effect after reset.\r\n"));
            return choices;
        case 'Q':
            uart_puts_P(PSTR("Q\r\n\r\nNot saved.\r\n"));
            return 0;						// quit does nothing: no install, no format
        default:
            break;
        }
    }
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Clears the screen and draws the menu.
static void _setup_draw(const config_t* cfg, uint8_t choices) {
    uart_putc(CORE_CHR_FF);
    core_delay_ms(SETUP_FF_PAUSE_MS);
    uart_puts_P(PSTR("Z80M setup\r\n"));
    _setup_item('1',PSTR("Baud rate"));
    uart_puts_P(uart_rate_name_P(cfg->baud));
    _setup_item('2',PSTR("Disk medium"));
    uart_puts_P((cfg->medium==CONFIG_MEDIUM_NOR)?PSTR("NOR flash"):PSTR("SD card"));
    _setup_item('3',PSTR("Soft serial (JP5)"));
    uart_puts_P((cfg->serial==CONFIG_SERIAL_ON)?PSTR("on"):PSTR("off"));
    _setup_item('4',PSTR("DIR names per line"));
    uart_putc((uint8_t)('0'+cpmpatch_names(cfg->dircols)));
    _setup_item('5',PSTR("Console bits"));
    uart_putc((cfg->console7==CONFIG_CONSOLE_7BIT)?'7':'8');
    _setup_item('6',PSTR("Properties"));
    uart_put_dec(props_count());
    uart_puts_P(PSTR(" of "));
    uart_put_dec(PROPS_COUNT);
    _setup_item('I',PSTR("Install XR.COM, XS.COM on A:"));
    _setup_yes_no(choices&SETUP_INSTALL);
    _setup_item('F',PSTR("Format NOR flash at this boot"));
    _setup_yes_no(choices&SETUP_FORMAT);
    uart_puts_P(PSTR("\r\n  D  Load defaults\r\n  S  Save and exit\r\n  Q  Quit without saving\r\n\r\nChoice: "));
}

// Prints "yes" or "no".
static void _setup_yes_no(uint8_t on) {
    uart_puts_P(on?PSTR("yes"):PSTR("no"));
}

// Starts a menu line, the value in one column.
static void _setup_item(char key, const char* label) {
    uint8_t n=(uint8_t)strlen_P(label);
    uart_puts_P(PSTR("\r\n  "));
    uart_putc((uint8_t)key);
    uart_puts_P(PSTR("  "));
    uart_puts_P(label);
    uart_putc(' ');
    for (n++;n<SETUP_DOTS_END;n++) {
        uart_putc('.');
    }
    uart_putc(' ');
}

// Waits for one key.
static uint8_t _setup_key() {
    int16_t c;
    while ((c=uart_read())<0) {
    }
    return _setup_upper((uint8_t)c);
}

// Upper-cases a letter.
static uint8_t _setup_upper(uint8_t c) {
    if (c>='a'&&c<='z') {
        c=(uint8_t)(c-('a'-'A'));
    }
    return c;
}

// Runs the properties page until an empty line.
static void _setup_props() {
    uint8_t slot[PROPS_SLOT];
    char line[SETUP_LINE_MAX+1];
    for (;;) {
        uart_putc(CORE_CHR_FF);
        core_delay_ms(SETUP_FF_PAUSE_MS);
        uart_puts_P(PSTR("Properties (saved at once, "));
        uart_put_dec(PROPS_VALUE_LEN);
        uart_puts_P(PSTR(" characters per value)\r\n\r\n"));
        for (uint8_t i=props_walk(PROPS_NONE,slot);i!=PROPS_NONE;i=props_walk(i,slot)) {
            uart_puts_P(PSTR("  "));
            for (uint8_t k=0;k<PROPS_SLOT;k++) {
                if (k==PROPS_KEY_LEN) {
                    uart_putc(PROPS_CHR_EQ);
                }
                if (slot[k]!=0) {
                    uart_putc(slot[k]);
                }
            }
            uart_puts_P(PSTR("\r\n"));
        }
        uart_puts_P(PSTR("\r\nNAME=VALUE sets, NAME= deletes, Enter returns.\r\n> "));
        if (_setup_line(line)==0) {
            return;
        }
        uint8_t err=props_assign(line);
        if (err!=PROPS_OK) {
            _setup_props_error(err);
        }
    }
}

// Reads one NAME=VALUE line; letters before the '=' are upper-cased.
static uint8_t _setup_line(char* line) {
    uint8_t n=0;
    uint8_t eq=0;
    for (;;) {
        int16_t c;
        while ((c=uart_read())<0) {
        }
        uint8_t b=(uint8_t)c;
        if (b==CORE_CHR_CR) {
            line[n]=0;
            uart_puts_P(PSTR("\r\n"));
            return n;
        }
        if (b==CORE_CHR_BS||b==CORE_CHR_DEL) {
            if (n>0) {
                n--;
                eq=(memchr(line,PROPS_CHR_EQ,n)!=NULL);	// a second '=' may have gone
                uart_puts_P(PSTR("\b \b"));
            }
            continue;
        }
        if (b<PROPS_CHR_FIRST||b>PROPS_CHR_LAST||n>=SETUP_LINE_MAX) {
            continue;
        }
        if (!eq) {
            b=_setup_upper(b);
        }
        if (b==PROPS_CHR_EQ) {
            eq=1;
        }
        line[n++]=(char)b;
        uart_putc(b);
    }
}

// Prints the message of a props_assign() error and waits a moment.
static void _setup_props_error(uint8_t err) {
    switch (err) {
        case PROPS_ERR_KEY:
            uart_puts_P(PSTR("Bad name: 1-8 characters A-Z 0-9 _"));
            break;
        case PROPS_ERR_NO_EQ:
            uart_puts_P(PSTR("No '=': NAME=VALUE or NAME="));
            break;
        case PROPS_ERR_LONG:
            uart_puts_P(PSTR("Value longer than "));
            uart_put_dec(PROPS_VALUE_LEN);
            uart_puts_P(PSTR(" characters"));
            break;
        case PROPS_ERR_FULL:
            uart_puts_P(PSTR("Store full"));
            break;
        case PROPS_ERR_NOT_FOUND:
            uart_puts_P(PSTR("Not found"));
            break;
        case PROPS_ERR_VALUE:
            uart_puts_P(PSTR("Bad character in the value"));
            break;
        default:
            uart_puts_P(PSTR("Not stored"));
            break;
    }
    core_delay_ms(SETUP_MSG_MS);
}
