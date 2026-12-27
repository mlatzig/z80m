#include <stdint.h>
#include <string.h>

#include "dir.h"

/*
 * Sort and fold, without CP/M calls (host-tested).
 *
 * Shell sort, not insertion sort: a drive has up to 1024
 * entries, and insertion sorting those is about half a million compares.
 * Halving gaps are enough here; the list is sorted once per scan.
 */

int8_t dir_cmp(const struct dir_entry *a, const struct dir_entry *b) {
    uint8_t i;

    if (a->user != b->user) {
        return (int8_t)((a->user < b->user) ? -1 : 1);
    }
    for (i = 0; i < DIR_NAME_LEN; i++) {
        if (a->name[i] != b->name[i]) {
            return (int8_t)(((uint8_t)a->name[i] < (uint8_t)b->name[i]) ? -1 : 1);
        }
    }
    return 0;
}

void dir_sort(struct dir_entry *v, uint16_t n) {
    static struct dir_entry tmp;
    uint16_t gap;
    uint16_t i;
    uint16_t j;

    for (gap = (uint16_t)(n / 2); gap > 0; gap = (uint16_t)(gap / 2)) {
        for (i = gap; i < n; i++) {
            memcpy(&tmp, &v[i], sizeof(tmp));
            j = i;
            while ((j >= gap) && (dir_cmp(&v[j - gap], &tmp) > 0)) {
                memcpy(&v[j], &v[j - gap], sizeof(tmp));
                j = (uint16_t)(j - gap);
            }
            memcpy(&v[j], &tmp, sizeof(tmp));
        }
    }
}

uint16_t dir_fold(struct dir_entry *v, uint16_t n) {
    uint16_t out = 0;
    uint16_t i;

    for (i = 0; i < n; i++) {
        if ((out > 0) && (dir_cmp(&v[out - 1], &v[i]) == 0)) {
            v[out - 1].records = (uint16_t)(v[out - 1].records + v[i].records);
            v[out - 1].attr = (uint8_t)(v[out - 1].attr | v[i].attr);
            continue;
        }
        if (out != i) {
            memcpy(&v[out], &v[i], sizeof(struct dir_entry));
        }
        out++;
    }
    return out;
}
