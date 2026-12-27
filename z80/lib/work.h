/*
 * The workspace: the free memory above the program.
 *
 * NOT AN ARRAY. z88dk's +cpm writes the zeroed data area into the .COM as
 * well, so a 16 KB array in BSS is 16 KB more file. The memory between the end of the program and the BDOS costs no
 * file bytes, and it grows by itself when the TPA does.
 */
#ifndef WORK_H
#define WORK_H

#include <stdint.h>

/* Bytes kept below the top of the TPA for the stack the crt puts there. */
#define WORK_STACK  512

/*
 * Finds the workspace.
 *
 * @param size (O) Bytes in it, 0 when there is none.
 * @return Its start, 0 when there is none.
 */
void *work_get(uint16_t *size);

#endif
