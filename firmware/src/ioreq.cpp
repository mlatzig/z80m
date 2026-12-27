// #######################################################################
// ###                                                                 ###
// ###            I/O Requests of the Z80 (Port Semantics)             ###
// ###                                                                 ###
// #######################################################################
#include "ioreq.h"
#include "disk.h"
#include "props.h"

#include <string.h>

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_ioreq_buf[IOREQ_BUF_SIZE];	// scratchpad $80-$FF
static ioreq_getc_t g_ioreq_getc;			// console: take a byte
static ioreq_ready_t g_ioreq_ready;			// console: byte waiting?
static ioreq_putc_t g_ioreq_putc;			// console: send a byte
static ioreq_cpm_t g_ioreq_cpm;				// warm boot: block of CCP+BDOS
static ioreq_ms_t g_ioreq_ms;				// uptime
static uint8_t g_ioreq_ser_on;				// soft serial in use
static ioreq_getc_t g_ioreq_ser_getc;		// soft serial: take a byte
static ioreq_ready_t g_ioreq_ser_ready;		// soft serial: byte waiting?
static ioreq_putc_t g_ioreq_ser_putc;		// soft serial: send a byte
static uint32_t g_ioreq_uptime;				// the last uptime reading (IN $10)
static uint8_t g_ioreq_trk_hi;				// track high byte, taken with the low byte
static uint8_t g_ioreq_sec_hi;				// sector high byte, taken with the low byte
static uint8_t g_ioreq_props;				// status of the last OUT $1A

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Sets the hooks and clears the scratchpad.
void ioreq_init(ioreq_getc_t getc, ioreq_ready_t ready, ioreq_putc_t putc, ioreq_cpm_t cpm, ioreq_ms_t ms) {
    g_ioreq_getc=getc;
    g_ioreq_ready=ready;
    g_ioreq_putc=putc;
    g_ioreq_cpm=cpm;
    g_ioreq_ms=ms;
    g_ioreq_ser_on=0;
    g_ioreq_uptime=0;
    memset(g_ioreq_buf,0,sizeof(g_ioreq_buf));
    g_ioreq_trk_hi=0;
    g_ioreq_sec_hi=0;
    g_ioreq_props=IOREQ_PROPS_FAIL;
}

// Connects the soft serial (CP/M UR1:/UP1:).
void ioreq_ser(uint8_t on, ioreq_getc_t getc, ioreq_ready_t ready, ioreq_putc_t putc) {
    g_ioreq_ser_on=on;
    g_ioreq_ser_getc=getc;
    g_ioreq_ser_ready=ready;
    g_ioreq_ser_putc=putc;
}

// Answers an IN of the Z80.
uint8_t ioreq_in(uint8_t port) {
    if (port>=IOREQ_PORT_BUF) {
        return g_ioreq_buf[port-IOREQ_PORT_BUF];
    }
    switch (port) {
        case IOREQ_PORT_CONSOLE: {
            int16_t c=g_ioreq_getc();
            return (c<0)?IOREQ_CONSOLE_EMPTY:(uint8_t)c;
        }
        case IOREQ_PORT_CONSTAT:
            return g_ioreq_ready()?IOREQ_CONSTAT_READY:IOREQ_CONSTAT_EMPTY;
        case IOREQ_PORT_DISK_IO:
            return disk_read(g_ioreq_buf);
        case IOREQ_PORT_DISK_SELECT:
            return disk_get_disk();
        case IOREQ_PORT_DISK_TRK_HI:
            return (uint8_t)(disk_get_track()>>8);
        case IOREQ_PORT_DISK_TRK_LO:
            return (uint8_t)disk_get_track();
        case IOREQ_PORT_DISK_SEC_HI:
            return (uint8_t)(disk_get_sector()>>8);
        case IOREQ_PORT_DISK_SEC_LO:
            return (uint8_t)disk_get_sector();
        case IOREQ_PORT_DISK_STATUS:
            return disk_status();
        case IOREQ_PORT_SER_ON:
            return g_ioreq_ser_on?IOREQ_SER_ON:IOREQ_SER_OFF;
        case IOREQ_PORT_SER_STAT:
            return (g_ioreq_ser_on&&g_ioreq_ser_ready())?IOREQ_CONSTAT_READY:IOREQ_CONSTAT_EMPTY;
        case IOREQ_PORT_SER: {
            int16_t c=g_ioreq_ser_on?g_ioreq_ser_getc():-1;
            return (c<0)?IOREQ_CONSOLE_EMPTY:(uint8_t)c;
        }
        case IOREQ_PORT_PROPS:
            return g_ioreq_props;
        case IOREQ_PORT_UPTIME0:
            g_ioreq_uptime=g_ioreq_ms();
            return (uint8_t)g_ioreq_uptime;
        case IOREQ_PORT_UPTIME1:
            return (uint8_t)(g_ioreq_uptime>>8);
        case IOREQ_PORT_UPTIME2:
            return (uint8_t)(g_ioreq_uptime>>16);
        case IOREQ_PORT_UPTIME3:
            return (uint8_t)(g_ioreq_uptime>>24);
        default:
            return IOREQ_DEFAULT;
    }
}

// Takes an OUT of the Z80.
void ioreq_out(uint8_t port, uint8_t b) {
    if (port>=IOREQ_PORT_BUF) {
        g_ioreq_buf[port-IOREQ_PORT_BUF]=b;
        return;
    }
    switch (port) {
        case IOREQ_PORT_CONSOLE:
            g_ioreq_putc(b);
            break;
        case IOREQ_PORT_SER:
            if (g_ioreq_ser_on) {
                g_ioreq_ser_putc(b);
            }
            break;
        case IOREQ_PORT_CPM_BLOCK:
            g_ioreq_cpm(b,g_ioreq_buf);
            break;
        case IOREQ_PORT_DISK_SYNC:
            disk_sync();
            break;
        case IOREQ_PORT_DISK_IO:
            disk_write(g_ioreq_buf);
            break;
        case IOREQ_PORT_DISK_SELECT:
            disk_select(b);
            break;
        case IOREQ_PORT_DISK_TRK_HI:
            g_ioreq_trk_hi=b;
            break;
        case IOREQ_PORT_DISK_TRK_LO:
            disk_track((uint16_t)((g_ioreq_trk_hi<<8)|b));
            break;
        case IOREQ_PORT_DISK_SEC_HI:
            g_ioreq_sec_hi=b;
            break;
        case IOREQ_PORT_DISK_SEC_LO:
            disk_sector((uint16_t)((g_ioreq_sec_hi<<8)|b));
            break;
        case IOREQ_PORT_PROPS: {
            uint8_t ok=0;
            if (b==IOREQ_PROPS_ACT_EXPAND) {
                ok=props_expand(g_ioreq_buf);
            } else if (b>=IOREQ_PROPS_ACT_PATH) {
                ok=props_path((uint8_t)(b-IOREQ_PROPS_ACT_PATH),&g_ioreq_buf[0],&g_ioreq_buf[1]);
            }
            g_ioreq_props=ok?IOREQ_PROPS_OK:IOREQ_PROPS_FAIL;
            break;
        }
        default:
            break;
    }
}
