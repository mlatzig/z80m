// #######################################################################
// ###                                                                 ###
// ###            Host Unit Tests - Setup Patches of the CP/M Image    ###
// ###                                                                 ###
// #######################################################################
// Built with the PC compiler (w64devkit g++), links firmware/src/cpmpatch.cpp.
// The patch points come from the real cpm_sym.h; the image is a fake one,
// a little larger than CPM_BIN. Exit code = number of failed checks.
#include "cpmpatch.h"
#include "config.h"
#include "cpm_sym.h"
#include "testlib.h"

#include <stdio.h>
#include <string.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
#define TEST_IMAGE_SIZE         6400		// fake image, larger than the real one
#define TEST_BLOCK_SIZE         128			// a warm boot block
#define TEST_CPM_BLOCKS         46			// CCP+BDOS blocks: ($FA00-$E300)/128
#define TEST_CBASE              0xE300		// load address of the image
#define TEST_FILL               0x5A		// every byte of the fake image
#define TEST_MASK_7BIT          0x7F		// AND operand for 7 bit
#define TEST_MASK_8BIT          0xFF		// AND operand for 8 bit

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_test_whole[TEST_IMAGE_SIZE];	// patched byte by byte over the image
static uint8_t g_test_blocks[TEST_IMAGE_SIZE];	// patched block by block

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
 * Patches the fake image byte by byte into g_test_whole.
 */
static void _test_whole();

/**
 * Tells whether an offset is one of the four patch points.
 *
 * @param ofs (I) Offset in the image.
 * @return 1 if it is.
 */
static uint8_t _test_is_point(uint16_t ofs);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Runs all checks.
int main() {
    // 1. index -> names per line
    test_check(cpmpatch_names(CONFIG_DIRCOLS_4)==4,"names_4");
    test_check(cpmpatch_names(CONFIG_DIRCOLS_5)==5,"names_5");
    test_check(cpmpatch_names(CONFIG_DIRCOLS_6)==6,"names_6");
    test_check(cpmpatch_names(CONFIG_DIRCOLS_3)==3,"names_3");

    // 2. factory: 4 names, 8 bit
    cpmpatch_init(CONFIG_DIRCOLS_4,CONFIG_CONSOLE_8BIT);
    test_check(cpmpatch_apply(CPM_SYM_DIRWID1,TEST_FILL)==4,"factory_dirwid1");
    test_check(cpmpatch_apply(CPM_SYM_DIRWID2,TEST_FILL)==3,"factory_dirwid2");
    test_check(cpmpatch_apply(CPM_SYM_CONIN_MASK,TEST_FILL)==TEST_MASK_8BIT,"factory_conin");
    test_check(cpmpatch_apply(CPM_SYM_CONOUT_MASK,TEST_FILL)==TEST_MASK_8BIT,"factory_conout");

    // 3. 3 names, 7 bit
    cpmpatch_init(CONFIG_DIRCOLS_3,CONFIG_CONSOLE_7BIT);
    test_check(cpmpatch_apply(CPM_SYM_DIRWID1,TEST_FILL)==3,"3_dirwid1");
    test_check(cpmpatch_apply(CPM_SYM_DIRWID2,TEST_FILL)==2,"3_dirwid2");
    test_check(cpmpatch_apply(CPM_SYM_CONIN_MASK,TEST_FILL)==TEST_MASK_7BIT,"7bit_conin");
    test_check(cpmpatch_apply(CPM_SYM_CONOUT_MASK,TEST_FILL)==TEST_MASK_7BIT,"7bit_conout");

    // 4. 6 names
    cpmpatch_init(CONFIG_DIRCOLS_6,CONFIG_CONSOLE_8BIT);
    test_check(cpmpatch_apply(CPM_SYM_DIRWID1,TEST_FILL)==6&&cpmpatch_apply(CPM_SYM_DIRWID2,TEST_FILL)==5,"6_names");

    // 5. every other byte unchanged
    cpmpatch_init(CONFIG_DIRCOLS_5,CONFIG_CONSOLE_7BIT);
    _test_whole();
    int others=1;
    int points=0;
    for (uint16_t i=0;i<TEST_IMAGE_SIZE;i++) {
        if (_test_is_point(i)) {
            points++;
        } else if (g_test_whole[i]!=TEST_FILL) {
            others=0;
            printf("  offset %u changed\n",i);
        }
    }
    test_check(others,"others_unchanged");
    test_check(points==4,"four_points");

    // 6. block by block (the warm boot path) equals the whole image
    for (uint16_t b=0;b<TEST_IMAGE_SIZE/TEST_BLOCK_SIZE;b++) {
        for (uint16_t i=0;i<TEST_BLOCK_SIZE;i++) {
            uint16_t ofs=(uint16_t)(b*TEST_BLOCK_SIZE+i);
            g_test_blocks[ofs]=cpmpatch_apply(ofs,TEST_FILL);
        }
    }
    test_check(memcmp(g_test_whole,g_test_blocks,TEST_IMAGE_SIZE)==0,"blocks_equal_whole");

    // 7. the points lie inside the image and the CCP points in the warm boot part
    test_check(CPM_SYM_CONOUT_MASK<TEST_IMAGE_SIZE&&CPM_SYM_CONIN_MASK<TEST_IMAGE_SIZE,"points_in_image");
    test_check(CPM_SYM_DIRWID1<TEST_CPM_BLOCKS*TEST_BLOCK_SIZE&&CPM_SYM_DIRWID2<TEST_CPM_BLOCKS*TEST_BLOCK_SIZE,"ccp_points_reloaded");
    test_check(CPM_SYM_CBASE==TEST_CBASE,"cbase");
    return test_result();
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Patches the fake image byte by byte into g_test_whole.
static void _test_whole() {
    for (uint16_t i=0;i<TEST_IMAGE_SIZE;i++) {
        g_test_whole[i]=cpmpatch_apply(i,TEST_FILL);
    }
}

// Tells whether an offset is one of the four patch points.
static uint8_t _test_is_point(uint16_t ofs) {
    return (ofs==CPM_SYM_DIRWID1)||(ofs==CPM_SYM_DIRWID2)||(ofs==CPM_SYM_CONIN_MASK)||(ofs==CPM_SYM_CONOUT_MASK);
}
