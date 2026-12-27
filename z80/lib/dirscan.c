#include <arch/cpm.h>
#include <stdint.h>

#include "cpmdef.h"
#include "dir.h"

/*
 * The directory scan: BDOS 17/18 with the caller's FCB, every returned entry
 * kept raw.
 *
 * The BDOS copies a whole directory record into the DMA buffer and returns
 * which of its four entries matched (0-3); the entry is read from there. It
 * matches the current user unless byte 0 of the FCB is '?', in which case it
 * returns every entry, free ones ($E5) included -- those are skipped here.
 *
 * Records of one entry: (EX & EXM) * 128 + RC. With EXM 1 an entry covers two
 * logical extents of 16 KB and RC counts only the last one, so a full entry
 * holds 256 records, not 128. EXM comes from the DPB of the drive scanned.
 */

#define _DIR_SLOT_MASK      0x03    /* entry within the record, from the BDOS */
#define _DIR_CHAR_MASK      0x7F
#define _DIR_RECS_PER_EX    128

static uint8_t _dir_rec[CPM_RECORD];

/*
 * EXM of the drive the FCB names: select it, read its DPB, select the
 * current one again. Location 4 is not touched, so a warm boot in between
 * would still come back to the caller's drive.
 *
 * @param drive (I) FCB byte 0: 0 or '?' current, 1-16 A-P.
 * @return EXM.
 */
static uint8_t _dir_exm(uint8_t drive) {
    uint8_t cur;
    uint8_t exm;

    if ((drive == 0) || (drive == '?')) {
        return ((const uint8_t *)cpm_bdos(CPM_BDOS_GETDPB, 0))[CPM_DPB_EXM];
    }
    cur = (uint8_t)cpm_bdos(CPM_BDOS_GETDSK, 0);
    cpm_bdos(CPM_BDOS_SETDSK, (uint8_t)(drive - 1));
    exm = ((const uint8_t *)cpm_bdos(CPM_BDOS_GETDPB, 0))[CPM_DPB_EXM];
    cpm_bdos(CPM_BDOS_SETDSK, cur);
    return exm;
}

uint16_t dir_scan(const void *fcb, struct dir_entry *v, uint16_t max, uint8_t *overflow) {
    const uint8_t *e;
    uint16_t n = 0;
    uint8_t exm;
    uint8_t r;
    uint8_t i;
    uint8_t attr;

    *overflow = 0;
    exm = _dir_exm(((const uint8_t *)fcb)[0]);

    cpm_bdos(CPM_BDOS_SETDMA, (uint16_t)_dir_rec);
    r = (uint8_t)cpm_bdos(CPM_BDOS_SEARCH, (uint16_t)fcb);
    while (r != CPM_FAIL) {
        e = &_dir_rec[(r & _DIR_SLOT_MASK) * CPM_ENTRY_BYTES];
        if (e[0] <= DIR_USER_MAX) {
            if (n < max) {
                attr = 0;
                if (e[CPM_FCB_TYPE] & CPM_ATTR_BIT) {
                    attr |= DIR_ATTR_RO;
                }
                if (e[CPM_FCB_TYPE + 1] & CPM_ATTR_BIT) {
                    attr |= DIR_ATTR_SYS;
                }
                if (e[CPM_FCB_TYPE + 2] & CPM_ATTR_BIT) {
                    attr |= DIR_ATTR_ARC;
                }
                v[n].user = e[0];
                for (i = 0; i < DIR_NAME_LEN; i++) {
                    v[n].name[i] = (char)(e[1 + i] & _DIR_CHAR_MASK);
                }
                v[n].attr = attr;
                v[n].pad = 0;
                v[n].records = (uint16_t)(((uint16_t)(e[CPM_FCB_EX] & exm) * _DIR_RECS_PER_EX) + e[CPM_FCB_RC]);
                n++;
            } else {
                *overflow = 1;
            }
        }
        r = (uint8_t)cpm_bdos(CPM_BDOS_NEXT, (uint16_t)fcb);
    }
    cpm_bdos(CPM_BDOS_SETDMA, CPM_DMA_DEFAULT);
    return n;
}
