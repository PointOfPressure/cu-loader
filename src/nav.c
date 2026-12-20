/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - cursor movement in the 4-column grid. */
#include "loader.h"
#include "os.h"

int nav_move(int n, int cursor, int key)
{
    int last = n - 1, col = cursor % 4, row = cursor / 4, last_row = last / 4;
    int t;

    if (n <= 0)
        return 0;
    switch (key) {
    case KEY_LEFT:
        return cursor > 0 ? cursor - 1 : last;
    case KEY_RIGHT:
        return cursor < last ? cursor + 1 : 0;
    case KEY_UP:
        if (row > 0)
            return cursor - 4;
        t = last_row * 4 + col;
        return t < last ? t : last;
    case KEY_DOWN:
        if (row < last_row) {
            t = cursor + 4;
            return t < last ? t : last;
        }
        return col < n ? col : last;
    }
    return cursor;
}

/* First visible row, moved as little as possible to show the cursor (3 rows). */
int nav_scroll(int cursor, int scroll)
{
    int row = cursor / 4;

    if (row < scroll)
        return row;
    if (row > scroll + 2)
        return row - 2;
    return scroll;
}
