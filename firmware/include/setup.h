// #######################################################################
// ###                                                                 ###
// ###                    Setup Menu (BIOS Setup)                      ###
// ###                                                                 ###
// #######################################################################
// Line-oriented, plain ASCII control: each screen starts with FF (clear
// screen on VT52 terminals, a harmless line feed on VT100), then a short
// pause so a slow panel can finish clearing.
//
// The menu works on a copy of the settings. Only S writes the EEPROM; the
// running rate never changes - a new rate takes effect after the next reset
// (the disk medium and the soft serial already at this boot: main reads
// the settings again).
// I (install XR.COM and XS.COM on A:) and F (format the NOR flash, asked
// first) are no settings: they are choices for this boot only; S keeps
// both, Q drops both (quitting does nothing).
#ifndef SETUP_H
#define SETUP_H 1

#include "config.h"

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Choices for this boot (setup_run() result) ===
#define SETUP_INSTALL           0x01		// install XR.COM and XS.COM on A:
#define SETUP_FORMAT            0x02		// format the NOR flash (then also install)

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Runs the setup menu until S (save) or Q (quit).
 *
 * @param active (I) The settings the board runs with; not changed.
 * @return SETUP_INSTALL and SETUP_FORMAT as chosen; 0 after Q.
 */
uint8_t setup_run(const config_t* active);

#endif
