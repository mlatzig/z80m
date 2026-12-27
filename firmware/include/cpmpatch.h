// #######################################################################
// ###                                                                 ###
// ###              Setup Patches of the CP/M Image                    ###
// ###                                                                 ###
// #######################################################################
// The controller writes two setup values into CPM_BIN while it copies it
// into the SRAM (cold boot) or into the scratchpad (warm boot blocks):
//
//   DIRWID1, DIRWID2   CCP, CP n: DIR names per line n and n-1
//   CONIN/CONOUT_MASK  BIOS, AND n: $FF (8 bit) or $7F (7 bit)
//
// The offsets are CPM_SYM_* of the generated cpm_sym.h (tools/cpmsym.sh,
// which also checks the opcodes). Every copied byte passes through
// cpmpatch_apply() with its offset in CPM_BIN; the warm boot blocks hold
// only CCP+BDOS, so the BIOS masks are written at cold boot only and stay.
//
// No AVR dependency: the host unit tests link this module.
#ifndef CPMPATCH_H
#define CPMPATCH_H 1

#include <stdint.h>

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Sets the values to patch from the settings.
 *
 * @param dircols (I) CONFIG_DIRCOLS_* (index, see config.h).
 * @param console7 (I) CONFIG_CONSOLE_*.
 */
void cpmpatch_init(uint8_t dircols, uint8_t console7);

/**
 * Gives the DIR names per line of a CONFIG_DIRCOLS_* index.
 *
 * @param dircols (I) CONFIG_DIRCOLS_*.
 * @return 3..6.
 */
uint8_t cpmpatch_names(uint8_t dircols);

/**
 * Gives the byte to write for one byte of CPM_BIN.
 *
 * @param ofs (I) Offset of the byte in CPM_BIN.
 * @param b (I) The byte in CPM_BIN.
 * @return b, or the setup value at a patch point.
 */
uint8_t cpmpatch_apply(uint16_t ofs, uint8_t b);

#endif
