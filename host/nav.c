/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - host test: cursor and scroll cases from tests/nav-cases.txt. */
#include <stdio.h>
#include <string.h>
#include "loader.h"
#include "os.h"

static int key_code(const char *k)
{
    static const struct { const char *n; int c; } keys[] = {
        { "LEFT", KEY_LEFT }, { "RIGHT", KEY_RIGHT }, { "UP", KEY_UP },
        { "DOWN", KEY_DOWN }, { "EXE", KEY_EXE }, { "EXIT", KEY_EXIT },
    };
    unsigned i;
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (!strcmp(keys[i].n, k))
            return keys[i].c;
    return -1;
}

int main(int argc, char **argv)
{
    FILE *f = fopen(argc > 1 ? argv[1] : "tests/nav-cases.txt", "r");
    char line[256], kind[16], key[16];
    int pass = 0, fail = 0, a, b, c, d, got;

    if (!f) {
        printf("FAIL cannot open nav cases\n");
        return 1;
    }
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || line[0] == '\n')
            continue;
        if (sscanf(line, "%15s", kind) != 1)
            continue;
        if (!strcmp(kind, "move") &&
            sscanf(line, "move %d %d %15s %d", &a, &b, key, &d) == 4) {
            got = nav_move(a, b, key_code(key));
            if (got == d) pass++;
            else { fail++; printf("  wrong: %s  -> got %d\n", strtok(line, "#"), got); }
        } else if (!strcmp(kind, "scroll") &&
                   sscanf(line, "scroll %d %d %d", &a, &c, &d) == 3) {
            got = nav_scroll(a, c);
            if (got == d) pass++;
            else { fail++; printf("  wrong: %s  -> got %d\n", strtok(line, "#"), got); }
        } else {
            fail++;
            printf("  cannot parse: %s", line);
        }
    }
    fclose(f);
    printf("nav: %d passed, %d failed\n", pass, fail);
    return fail != 0 || pass == 0;
}
