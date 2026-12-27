// #######################################################################
// ###                                                                 ###
// ###             Host Unit Tests - I/O Request Semantics             ###
// ###                                                                 ###
// #######################################################################
// Runs firmware/src/ioreq.cpp with fake console hooks. Exit code = number
// of failed checks.
#include "ioreq.h"
#include "disk.h"
#include "props.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Fake console ===
#define TEST_QUEUE_SIZE         16			// bytes the fake RX can hold
#define TEST_LOG_SIZE           16			// bytes the fake TX can log

// === Fake card ===
#define TEST_CARD_FIRST         100			// first block of disk A
#define TEST_CARD_BLOCKS        4			// blocks the fake card holds

// === Fake EEPROM ===
#define TEST_EEPROM_SIZE        1024		// bytes of the ATmega328P's EEPROM

// === Fake CP/M image ===
#define TEST_CPM_BLOCK_COUNT    46			// CCP+BDOS blocks: ($FA00-$E300)/128

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_test_rx[TEST_QUEUE_SIZE];	// fake RX queue
static uint8_t g_test_rx_len;				// bytes queued
static uint8_t g_test_rx_pos;				// next byte to hand out
static uint8_t g_test_tx[TEST_LOG_SIZE];	// fake TX log
static uint8_t g_test_tx_len;				// bytes logged
static uint16_t g_test_hook_calls;			// calls of any hook
static uint32_t g_test_ms;					// what the uptime hook gives
static uint16_t g_test_ms_calls;			// calls of the uptime hook
static int16_t g_test_ser_rx;				// soft serial: byte waiting (-1 none)
static int16_t g_test_ser_tx;				// soft serial: last byte sent (-1 none)
static uint8_t g_test_card[TEST_CARD_BLOCKS][DISK_BLOCK_SIZE];	// fake card
static uint32_t g_test_card_writes;			// block writes
static uint8_t g_test_ee[TEST_EEPROM_SIZE];	// fake EEPROM of the property store

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Fake getc: next queued byte or -1.
 *
 * @return Byte or -1.
 */
static int16_t _test_getc();

/**
 * Fake ready: whether a queued byte is left.
 *
 * @return 1 if a byte is waiting.
 */
static uint8_t _test_ready();

/**
 * Fake putc: logs the byte.
 *
 * @param b (I) Byte.
 */
static void _test_putc(uint8_t b);

/**
 * Block read of the fake card (blocks 100-103).
 *
 * @param lba (I) Block.
 * @param buf (O) 512 bytes.
 * @return 1 = ok.
 */
static uint8_t _test_blk_rd(uint32_t lba, uint8_t* buf);

/**
 * Block write of the fake card (blocks 100-103).
 *
 * @param lba (I) Block.
 * @param buf (I) 512 bytes.
 * @return 1 = ok.
 */
static uint8_t _test_blk_wr(uint32_t lba, uint8_t* buf);

/**
 * Fake CP/M image: block n holds the byte n+1 throughout; TEST_CPM_BLOCK_COUNT blocks.
 *
 * @param n (I) Block.
 * @param dst (O) 128 bytes.
 * @return 1 = block exists.
 */
static uint8_t _test_cpm_block(uint8_t n, uint8_t* dst);

/**
 * Soft serial hook: takes g_test_ser_rx.
 *
 * @return Byte or -1.
 */
static int16_t _test_ser_getc();

/**
 * Soft serial hook: a byte waits?
 *
 * @return 1 if g_test_ser_rx holds one.
 */
static uint8_t _test_ser_ready();

/**
 * Soft serial hook: logs the byte.
 *
 * @param b (I) Byte.
 */
static void _test_ser_putc(uint8_t b);

/**
 * Uptime hook: gives g_test_ms and counts the call.
 *
 * @return g_test_ms.
 */
static uint32_t _test_ms();

/**
 * Fake EEPROM read.
 *
 * @param addr (I) EEPROM address.
 * @param buf (O) len bytes.
 * @param len (I) Bytes.
 */
static void _test_ee_rd(uint16_t addr, uint8_t* buf, uint8_t len);

/**
 * Fake EEPROM write.
 *
 * @param addr (I) EEPROM address.
 * @param buf (I) len bytes.
 * @param len (I) Bytes.
 */
static void _test_ee_wr(uint16_t addr, const uint8_t* buf, uint8_t len);

/**
 * Empties the fake console and the hook counter, then calls ioreq_init().
 */
static void _test_reset();

/**
 * Tells whether every scratchpad port reads port^x ($00 for x=$00).
 *
 * @param x (I) Value XORed with the port number, $00 = all zero.
 * @return 1 if all 128 bytes match.
 */
static uint8_t _test_buf_is(uint8_t x);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Entry point.
int main() {
    // console in
    _test_reset();
    test_check(ioreq_in(IOREQ_PORT_CONSOLE)==0x00,"console in: empty reads $00");
    test_check(ioreq_in(IOREQ_PORT_CONSTAT)==0x00,"constat: empty reads $00");
    g_test_rx[0]='a';
    g_test_rx[1]=0xFE;
    g_test_rx_len=2;
    test_check(ioreq_in(IOREQ_PORT_CONSTAT)==0xFF,"constat: waiting byte reads $FF");
    test_check(ioreq_in(IOREQ_PORT_CONSTAT)==0xFF,"constat: does not consume");
    test_check(ioreq_in(IOREQ_PORT_CONSOLE)=='a',"console in: first byte");
    test_check(ioreq_in(IOREQ_PORT_CONSOLE)==0xFE,"console in: second byte");
    test_check(ioreq_in(IOREQ_PORT_CONSOLE)==0x00,"console in: empty again");
    test_check(ioreq_in(IOREQ_PORT_CONSTAT)==0x00,"constat: empty again");

    // console out
    _test_reset();
    ioreq_out(IOREQ_PORT_CONSOLE,'x');
    ioreq_out(IOREQ_PORT_CONSOLE,0x00);
    test_check(g_test_tx_len==2&&g_test_tx[0]=='x'&&g_test_tx[1]==0x00,"console out: bytes reach putc");
    ioreq_out(IOREQ_PORT_CONSTAT,'y');
    test_check(g_test_tx_len==2,"constat out: ignored");

    // scratchpad
    _test_reset();
    test_check(_test_buf_is(0x00),"scratchpad: zero after init");
    for (uint16_t p=IOREQ_PORT_BUF;p<=0xFF;p++) {
        ioreq_out((uint8_t)p,(uint8_t)(p^0x5A));
    }
    test_check(_test_buf_is(0x5A),"scratchpad: 128 distinct bytes kept");
    test_check(g_test_hook_calls==0,"scratchpad: no console hook called");
    ioreq_out(0xFF,0x11);
    test_check(ioreq_in(0xFF)==0x11&&ioreq_in(0xFE)==(0xFE^0x5A),"scratchpad: last port on its own");
    ioreq_out(IOREQ_PORT_BUF,0x22);
    test_check(ioreq_in(IOREQ_PORT_BUF)==0x22&&ioreq_in(0x81)==(0x81^0x5A),"scratchpad: first port on its own");

    // unknown ports
    _test_reset();
    for (uint16_t p=IOREQ_PORT_BUF;p<=0xFF;p++) {
        ioreq_out((uint8_t)p,(uint8_t)(p^0xA5));
    }
    g_test_rx[0]='z';
    g_test_rx_len=1;
    test_check(ioreq_in(0x00)==IOREQ_DEFAULT,"unknown: $00 reads $FF");
    test_check(ioreq_in(0x07)==IOREQ_DEFAULT,"unknown: $07 reads $FF");
    test_check(ioreq_in(0x7F)==IOREQ_DEFAULT,"unknown: $7F reads $FF (not scratchpad)");
    ioreq_out(0x00,0x33);
    ioreq_out(0x03,0x33);
    ioreq_out(0x7F,0x33);
    test_check(_test_buf_is(0xA5),"unknown: writes leave the scratchpad alone");
    test_check(g_test_hook_calls==0,"unknown: no console hook called");
    test_check(g_test_rx_pos==0,"unknown: waiting byte not consumed");

    // disk ports: disk A at block 100, B-D absent
    {
        static const uint32_t start[DISK_COUNT]={TEST_CARD_FIRST,0,0,0};
        disk_init(_test_blk_rd,_test_blk_wr,start);
    }
    _test_reset();
    ioreq_out(IOREQ_PORT_DISK_SELECT,0);
    ioreq_out(IOREQ_PORT_DISK_TRK_HI,0);
    ioreq_out(IOREQ_PORT_DISK_TRK_LO,0);
    ioreq_out(IOREQ_PORT_DISK_SEC_HI,0);
    ioreq_out(IOREQ_PORT_DISK_SEC_LO,5);
    for (uint16_t p=IOREQ_PORT_BUF;p<=0xFF;p++) {
        ioreq_out((uint8_t)p,(uint8_t)(p^0x33));
    }
    ioreq_out(IOREQ_PORT_DISK_IO,0);
    test_check(ioreq_in(IOREQ_PORT_DISK_STATUS)==DISK_OK,"disk: write status ok");
    test_check(g_test_card_writes==0,"disk: write stays in the buffer");
    ioreq_out(IOREQ_PORT_DISK_SYNC,0);
    test_check(g_test_card_writes==1&&g_test_card[1][128]==(0x80^0x33)&&g_test_card[1][255]==(0xFF^0x33),"disk: $06 flushes sector 5 to block 101 offset 128");
    for (uint16_t p=IOREQ_PORT_BUF;p<=0xFF;p++) {
        ioreq_out((uint8_t)p,0);
    }
    ioreq_out(IOREQ_PORT_DISK_SEC_LO,9);
    ioreq_in(IOREQ_PORT_DISK_IO);			// another block: sector 5 must come from the card
    ioreq_out(IOREQ_PORT_DISK_SEC_LO,5);
    for (uint16_t p=IOREQ_PORT_BUF;p<=0xFF;p++) {
        ioreq_out((uint8_t)p,0);
    }
    test_check(ioreq_in(IOREQ_PORT_DISK_IO)==DISK_OK,"disk: IN $08 returns ok");
    test_check(_test_buf_is(0x33),"disk: read back into the scratchpad");
    ioreq_out(IOREQ_PORT_DISK_TRK_HI,0x03);
    test_check(disk_get_track()==0,"disk: track taken only with the low byte");
    ioreq_out(IOREQ_PORT_DISK_TRK_LO,0xFF);
    ioreq_out(IOREQ_PORT_DISK_SEC_HI,0x00);
    ioreq_out(IOREQ_PORT_DISK_SEC_LO,0x1F);
    test_check(ioreq_in(IOREQ_PORT_DISK_TRK_HI)==0x03&&ioreq_in(IOREQ_PORT_DISK_TRK_LO)==0xFF,"disk: track 1023 reads back");
    test_check(ioreq_in(IOREQ_PORT_DISK_SEC_HI)==0x00&&ioreq_in(IOREQ_PORT_DISK_SEC_LO)==0x1F,"disk: sector 31 reads back");
    ioreq_out(IOREQ_PORT_DISK_SELECT,1);
    test_check(ioreq_in(IOREQ_PORT_DISK_SELECT)==1,"disk: select reads back");
    test_check(ioreq_in(IOREQ_PORT_DISK_IO)==DISK_ERR_NODISK&&ioreq_in(IOREQ_PORT_DISK_STATUS)==DISK_ERR_NODISK,"disk: absent B gives NODISK");
    test_check(_test_buf_is(0x33),"disk: error leaves the scratchpad alone");
    ioreq_out(IOREQ_PORT_DISK_SELECT,0);
    ioreq_out(IOREQ_PORT_DISK_TRK_HI,0x04);
    ioreq_out(IOREQ_PORT_DISK_TRK_LO,0x00);
    test_check(ioreq_in(IOREQ_PORT_DISK_IO)==DISK_ERR_RANGE,"disk: track 1024 gives RANGE");
    test_check(g_test_hook_calls==0,"disk: no console hook called");

    // warm boot blocks: OUT $05 n copies block n of the CP/M image
    _test_reset();
    ioreq_out(IOREQ_PORT_CPM_BLOCK,0);
    test_check(_test_buf_is(0x00)==0&&ioreq_in(IOREQ_PORT_BUF)==1&&ioreq_in(IOREQ_PORT_BUF+IOREQ_BUF_SIZE-1)==1,"cpm block 0 into the scratchpad");
    ioreq_out(IOREQ_PORT_CPM_BLOCK,TEST_CPM_BLOCK_COUNT-1);
    test_check(ioreq_in(IOREQ_PORT_BUF)==TEST_CPM_BLOCK_COUNT&&ioreq_in(IOREQ_PORT_BUF+IOREQ_BUF_SIZE-1)==TEST_CPM_BLOCK_COUNT,"cpm block: the last one into the scratchpad");
    ioreq_out(IOREQ_PORT_CPM_BLOCK,TEST_CPM_BLOCK_COUNT);
    test_check(ioreq_in(IOREQ_PORT_BUF)==TEST_CPM_BLOCK_COUNT,"cpm block past the end leaves the scratchpad alone");
    test_check(g_test_hook_calls==0,"cpm block: no console hook called");

    // uptime: IN $10 takes a reading, $11-$13 give the same one
    _test_reset();
    g_test_ms=0x12345678UL;
    test_check(ioreq_in(IOREQ_PORT_UPTIME0)==0x78,"uptime: IN $10 gives bits 0-7");
    g_test_ms=0xAABBCCDDUL;
    test_check(ioreq_in(IOREQ_PORT_UPTIME1)==0x56&&ioreq_in(IOREQ_PORT_UPTIME2)==0x34&&ioreq_in(IOREQ_PORT_UPTIME3)==0x12,"uptime: $11-$13 give the latched reading");
    test_check(g_test_ms_calls==1,"uptime: only IN $10 reads the clock");
    test_check(ioreq_in(0x1E)==IOREQ_DEFAULT,"uptime: $1E is not served");
    test_check(_test_buf_is(0x00),"uptime: the scratchpad is untouched");
    test_check(g_test_hook_calls==0,"uptime: no console hook called");

    // soft serial: off without ioreq_ser(), then on through the hooks
    _test_reset();
    g_test_ser_rx=0x5A;
    g_test_ser_tx=-1;
    test_check(ioreq_in(IOREQ_PORT_SER_ON)==IOREQ_SER_OFF,"ser: $03 off without hooks");
    test_check(ioreq_in(IOREQ_PORT_SER_STAT)==IOREQ_CONSTAT_EMPTY&&ioreq_in(IOREQ_PORT_SER)==IOREQ_CONSOLE_EMPTY,"ser off: $04 empty, $0F gives $00");
    ioreq_out(IOREQ_PORT_SER,0x33);
    test_check(g_test_ser_tx==-1,"ser off: OUT $0F discarded");
    ioreq_ser(1,_test_ser_getc,_test_ser_ready,_test_ser_putc);
    test_check(ioreq_in(IOREQ_PORT_SER_ON)==IOREQ_SER_ON,"ser: $03 on");
    test_check(ioreq_in(IOREQ_PORT_SER_STAT)==IOREQ_CONSTAT_READY,"ser on: $04 a byte waits");
    test_check(ioreq_in(IOREQ_PORT_SER)==0x5A&&ioreq_in(IOREQ_PORT_SER_STAT)==IOREQ_CONSTAT_EMPTY,"ser on: $0F takes it, then empty");
    test_check(ioreq_in(IOREQ_PORT_SER)==IOREQ_CONSOLE_EMPTY,"ser on: $0F with nothing waiting gives $00");
    ioreq_out(IOREQ_PORT_SER,0x33);
    test_check(g_test_ser_tx==0x33,"ser on: OUT $0F sends");
    test_check(g_test_hook_calls==0,"ser: no console hook called");
    ioreq_init(_test_getc,_test_ready,_test_putc,_test_cpm_block,_test_ms);
    test_check(ioreq_in(IOREQ_PORT_SER_ON)==IOREQ_SER_OFF,"ser: init switches it off again");

    // properties: status latch, EXPAND and PATH through the scratchpad
    _test_reset();
    memset(g_test_ee,0xFF,sizeof(g_test_ee));
    props_init(_test_ee_rd,_test_ee_wr);
    test_check(ioreq_in(IOREQ_PORT_PROPS)==IOREQ_PROPS_FAIL,"props: fail before any OUT");
    props_assign("F=D:T.TXT");
    const char* line="TYPE %F";
    for (uint8_t i=0;i<=strlen(line);i++) {
        ioreq_out((uint8_t)(IOREQ_PORT_BUF+i),(uint8_t)line[i]);
    }
    ioreq_out(IOREQ_PORT_PROPS,IOREQ_PROPS_ACT_EXPAND);
    char got[IOREQ_BUF_SIZE];
    for (uint8_t i=0;i<IOREQ_BUF_SIZE;i++) {
        got[i]=(char)ioreq_in((uint8_t)(IOREQ_PORT_BUF+i));
    }
    test_check(ioreq_in(IOREQ_PORT_PROPS)==IOREQ_PROPS_OK&&strcmp(got,"TYPE D:T.TXT")==0,"props: EXPAND in the scratchpad");
    test_check(ioreq_in(IOREQ_PORT_PROPS)==IOREQ_PROPS_OK,"props: status stays until the next OUT");
    ioreq_out(IOREQ_PORT_PROPS,IOREQ_PROPS_ACT_PATH);
    test_check(ioreq_in(IOREQ_PORT_PROPS)==IOREQ_PROPS_FAIL,"props: no PATH, no entry 0");
    props_assign("PATH=A0,B3");
    ioreq_out(IOREQ_PORT_PROPS,IOREQ_PROPS_ACT_PATH+1);
    test_check(ioreq_in(IOREQ_PORT_PROPS)==IOREQ_PROPS_OK&&ioreq_in(IOREQ_PORT_BUF)==1&&ioreq_in(IOREQ_PORT_BUF+1)==3,"props: PATH entry 1 is B3");
    ioreq_out(IOREQ_PORT_PROPS,IOREQ_PROPS_ACT_PATH+2);
    test_check(ioreq_in(IOREQ_PORT_PROPS)==IOREQ_PROPS_FAIL,"props: PATH entry 2 does not exist");
    ioreq_out(IOREQ_PORT_PROPS,0x01);
    test_check(ioreq_in(IOREQ_PORT_PROPS)==IOREQ_PROPS_FAIL,"props: an unknown action fails");
    test_check(g_test_hook_calls==0,"props: no console hook called");
    ioreq_init(_test_getc,_test_ready,_test_putc,_test_cpm_block,_test_ms);
    test_check(ioreq_in(IOREQ_PORT_PROPS)==IOREQ_PROPS_FAIL,"props: init resets the status");

    // init clears
    ioreq_init(_test_getc,_test_ready,_test_putc,_test_cpm_block,_test_ms);
    test_check(_test_buf_is(0x00),"init: clears a used scratchpad");

    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Fake getc: next queued byte or -1.
static int16_t _test_getc() {
    g_test_hook_calls++;
    if (g_test_rx_pos>=g_test_rx_len) {
        return -1;
    }
    return g_test_rx[g_test_rx_pos++];
}

// Fake ready: whether a queued byte is left.
static uint8_t _test_ready() {
    g_test_hook_calls++;
    return (uint8_t)(g_test_rx_pos<g_test_rx_len);
}

// Fake putc: logs the byte.
static void _test_putc(uint8_t b) {
    g_test_hook_calls++;
    if (g_test_tx_len<TEST_LOG_SIZE) {
        g_test_tx[g_test_tx_len++]=b;
    }
}

// Block read of the fake card (blocks 100-103).
static uint8_t _test_blk_rd(uint32_t lba, uint8_t* buf) {
    if ((lba<TEST_CARD_FIRST)||(lba>=TEST_CARD_FIRST+TEST_CARD_BLOCKS)) {
        return 0;
    }
    memcpy(buf,g_test_card[lba-TEST_CARD_FIRST],DISK_BLOCK_SIZE);
    return 1;
}

// Block write of the fake card (blocks 100-103).
static uint8_t _test_blk_wr(uint32_t lba, uint8_t* buf) {
    if ((lba<TEST_CARD_FIRST)||(lba>=TEST_CARD_FIRST+TEST_CARD_BLOCKS)) {
        return 0;
    }
    memcpy(g_test_card[lba-TEST_CARD_FIRST],buf,DISK_BLOCK_SIZE);
    g_test_card_writes++;
    return 1;
}

// Fake CP/M image: block n holds the byte n+1 throughout; TEST_CPM_BLOCK_COUNT blocks.
static uint8_t _test_cpm_block(uint8_t n, uint8_t* dst) {
    if (n>=TEST_CPM_BLOCK_COUNT) {
        return 0;
    }
    memset(dst,n+1,IOREQ_BUF_SIZE);
    return 1;
}

// Soft serial hook: takes g_test_ser_rx.
static int16_t _test_ser_getc() {
    int16_t c=g_test_ser_rx;
    g_test_ser_rx=-1;
    return c;
}

// Soft serial hook: a byte waits?
static uint8_t _test_ser_ready() {
    return g_test_ser_rx>=0;
}

// Soft serial hook: logs the byte.
static void _test_ser_putc(uint8_t b) {
    g_test_ser_tx=b;
}

// Uptime hook: gives g_test_ms and counts the call.
static uint32_t _test_ms() {
    g_test_ms_calls++;
    return g_test_ms;
}

// Empties the fake console and the hook counter, then calls ioreq_init().
static void _test_reset() {
    g_test_rx_len=0;
    g_test_rx_pos=0;
    g_test_tx_len=0;
    ioreq_init(_test_getc,_test_ready,_test_putc,_test_cpm_block,_test_ms);
    g_test_hook_calls=0;
    g_test_ms_calls=0;
}

// Tells whether every scratchpad port reads port^x ($00 for x=$00).
static uint8_t _test_buf_is(uint8_t x) {
    for (uint16_t p=IOREQ_PORT_BUF;p<=0xFF;p++) {
        uint8_t want=(x==0x00)?0x00:(uint8_t)(p^x);
        if (ioreq_in((uint8_t)p)!=want) {
            return 0;
        }
    }
    return 1;
}

// Fake EEPROM read.
static void _test_ee_rd(uint16_t addr, uint8_t* buf, uint8_t len) {
    memcpy(buf,&g_test_ee[addr],len);
}

// Fake EEPROM write.
static void _test_ee_wr(uint16_t addr, const uint8_t* buf, uint8_t len) {
    memcpy(&g_test_ee[addr],buf,len);
}
