/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - is the calculator in CASIO's Exam Mode?
 *
 * Used by the host tests only: no loader function calls it (tests/check-loader.py). NOTES.md, "Exam Mode". */
#include "loader.h"

static u16 rd16(const u8 *p)
{
    return (u16)((p[0] << 8) | p[1]);
}

int exam_state(const u8 *log)
{
    int i, k, first = -1;

    for (i = 0; i < EXAM_SLOTS; i++) {
        const u8 *s = log + i * EXAM_SLOT;
        for (k = 0; k < EXAM_SLOT && s[k] == 0xFF; k++)
            ;
        if (k == EXAM_SLOT) {
            first = i;
            break;
        }
    }
    if (first < 0)
        return EXAM_UNKNOWN;                /* no free slot: the OS never leaves it so */
    for (i = first - 1; i >= 0; i--) {
        const u8 *s = log + i * EXAM_SLOT;
        if (rd16(s) != 0x0FFF)
            continue;                       /* not committed: the OS skips it too */
        if (rd16(s + 2) == 0x9505 || rd16(s + 2) == 0x0000)
            return EXAM_OFF;
        if (rd16(s + 2) == 0x95FF)
            return EXAM_ON;
        return EXAM_UNKNOWN;
    }
    return EXAM_OFF;                        /* no record: never been in Exam Mode */
}
