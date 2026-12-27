// #######################################################################
// ###                                                                 ###
// ###                   SRAM Test (no AVR dependency)                 ###
// ###                                                                 ###
// #######################################################################
#include "ramtest.h"

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
#define RAMTEST_SIZE            65536UL		// bytes per pass
#define RAMTEST_END             (2UL*RAMTEST_SIZE)

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Gets the test pattern of an address.
uint8_t ramtest_pattern(uint16_t addr) {
    return (uint8_t)((addr>>8)^addr);
}

// Starts a test run.
void ramtest_begin(ramtest_t* t, ramtest_write_t w, ramtest_xchg_t x) {
    t->write=w;
    t->xchg=x;
    t->pos=0;
    t->error=0;
    t->err_addr=0;
    t->err_wrote=0;
    t->err_read=0;
}

// Runs the next bytes of the test.
uint8_t ramtest_step(ramtest_t* t, uint16_t n) {
    while (n-- && t->pos<RAMTEST_END) {
        uint16_t addr=(uint16_t)t->pos;
        uint8_t p=ramtest_pattern(addr);
        if (t->pos<RAMTEST_SIZE) {
            t->write(addr,p);
        } else {
            uint8_t r=t->xchg(addr,0x00);
            if (!t->error && r!=p) {
                t->error=1;
                t->err_addr=addr;
                t->err_wrote=p;
                t->err_read=r;
            }
        }
        t->pos++;
    }
    if (t->pos<RAMTEST_END) {
        return RAMTEST_RUNNING;
    }
    return t->error?RAMTEST_ERROR:RAMTEST_OK;
}
