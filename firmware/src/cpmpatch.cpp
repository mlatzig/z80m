// #######################################################################
// ###                                                                 ###
// ###              Setup Patches of the CP/M Image                    ###
// ###                                                                 ###
// #######################################################################
#include "cpmpatch.h"
#include "config.h"
#include "cpm_sym.h"

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Operands ===
#define CPMPATCH_MASK_8BIT      0xFF		// AND $FF: all bits through
#define CPMPATCH_MASK_7BIT      0x7F		// AND $7F: bit 7 cleared
#define CPMPATCH_NAMES_MIN      4			// names of CONFIG_DIRCOLS_4, index 0
#define CPMPATCH_NAMES_3        3			// names of CONFIG_DIRCOLS_3, the last index

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint8_t g_cpmpatch_names=CPMPATCH_NAMES_MIN;	// operand of DIRWID1 (DIRWID2: one less)
static uint8_t g_cpmpatch_mask=CPMPATCH_MASK_8BIT;	// operand of both console masks

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Sets the values to patch from the settings.
void cpmpatch_init(uint8_t dircols, uint8_t console7) {
    g_cpmpatch_names=cpmpatch_names(dircols);
    g_cpmpatch_mask=(console7==CONFIG_CONSOLE_7BIT)?CPMPATCH_MASK_7BIT:CPMPATCH_MASK_8BIT;
}

// Gives the DIR names per line of a CONFIG_DIRCOLS_* index.
uint8_t cpmpatch_names(uint8_t dircols) {
    return (dircols==CONFIG_DIRCOLS_3)?CPMPATCH_NAMES_3:(uint8_t)(CPMPATCH_NAMES_MIN+dircols);
}

// Gives the byte to write for one byte of CPM_BIN.
uint8_t cpmpatch_apply(uint16_t ofs, uint8_t b) {
    if (ofs==CPM_SYM_DIRWID1) {
        return g_cpmpatch_names;
    }
    if (ofs==CPM_SYM_DIRWID2) {
        return (uint8_t)(g_cpmpatch_names-1);
    }
    if ((ofs==CPM_SYM_CONIN_MASK)||(ofs==CPM_SYM_CONOUT_MASK)) {
        return g_cpmpatch_mask;
    }
    return b;
}
