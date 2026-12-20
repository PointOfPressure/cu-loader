/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - V1OSAPP: an add-in hands over to one of Casio's own apps.
 *
 * The request. When this OS's HOME is known (home_known(): OS 02.00 and 02.20, its
 * key poster and HOME's cursor and app table proved at start), the info list carries
 * tag 0x21 = the address of osapp_req (16 bytes, P1). An add-in that wants one of
 * Casio's apps writes the app's name there as the OS's own app table spells it
 * ("@SSHEET", "@PYTHON", "@CONICS", ...: '@', then A-Z, 0-9 or '-', a NUL, at most 15
 * characters) and returns OSAPP_EXIT. The loader leaves at once (no "home" add-in, no
 * menu); loader_main puts HOME's cursor on that app and posts EXE through the OS's own
 * key poster, so HOME opens it exactly as when the student presses EXE on it (HOME's
 * own checks, Exam Mode's included). A name HOME does not have, or a bad request: an
 * ordinary exit. A loader without this gives no tag 0x21: add-ins must not use the
 * code then (it would only be an ordinary exit there).
 *
 * The return record (cu_return_mem: 32 bytes at the top of the loader's 64 KiB, P2):
 * 'CURT', the add-in's file name NUL-padded to 24 bytes, FNV-1a 32 of those 28 bytes.
 * Written when the hand-over was posted. The next TOOLS on HOME (menu_run) erases it
 * and starts that add-in again at once, so HOME, TOOLS goes back to where the student
 * was; leaving it then shows the menu as usual. Anything wrong with the record (one of
 * Casio's apps wrote over it, the add-in is gone): erased, the menu. A power-on start
 * erases it too. */
#include "loader.h"
#include "os.h"
#include "util.h"

char osapp_req[OSAPP_REQ] __attribute__((aligned(32)));
int osapp_pos = -1;                 /* HOME's position of the app to open, or -1 */
static char osapp_from[24];         /* the add-in that asked (its file name) */

void osapp_reset(void)
{
    mem_set(osapp_req, 0, OSAPP_REQ);
    osapp_pos = -1;
    osapp_from[0] = 0;
}

/* The app the request names, as a HOME position, or -1. The request is used up. */
int osapp_take(void)
{
    char name[OSAPP_REQ];
    int i, c;

    for (i = 0; i < OSAPP_REQ && osapp_req[i]; i++)
        name[i] = osapp_req[i];
    mem_set(osapp_req, 0, OSAPP_REQ);
    if (i < 2 || i == OSAPP_REQ || name[0] != '@')
        return -1;
    name[i] = 0;
    while (--i > 0) {
        c = name[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-'))
            return -1;
    }
    return home_app_pos(name);
}

/* launch(): add-in a returned OSAPP_EXIT. 1 if the hand-over is set up (stop there). */
int osapp_exit(const struct addin *a)
{
    int pos, i;

    if (!home_known())
        return 0;
    pos = osapp_take();
    if (pos < 0)
        return 0;
    osapp_from[0] = 0;
    for (i = 0; a->fname && a->fname[i] && i < 23; i++)
        osapp_from[i] = a->fname[i];
    osapp_from[i] = 0;
    if (a->fname && a->fname[i])
        osapp_from[0] = 0;                  /* too long for the record: no return */
    osapp_pos = pos;
    return 1;
}

static u32 fnv(const u8 *p, int n)
{
    u32 h = 0x811C9DC5u;
    while (n--)
        h = (h ^ *p++) * 0x01000193u;
    return h;
}

void return_clear(void)
{
    int i;
    for (i = 0; i < 32; i++)
        cu_return_mem[i] = 0;
}

static void return_set(const char *fname)
{
    u8 r[32];
    u32 h;
    int i;

    mem_set(r, 0, 32);
    r[0] = 'C'; r[1] = 'U'; r[2] = 'R'; r[3] = 'T';
    for (i = 0; i < 23 && fname[i]; i++)
        r[4 + i] = (u8)fname[i];
    h = fnv(r, 28);
    r[28] = (u8)(h >> 24); r[29] = (u8)(h >> 16); r[30] = (u8)(h >> 8); r[31] = (u8)h;
    for (i = 0; i < 32; i++)
        cu_return_mem[i] = r[i];
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* The add-in the return record names, as an index in addins[] (after scan_addins), or
   -1. The record is erased either way: it is used once. */
int return_pick(void)
{
    u8 r[32];
    u32 h;
    int i, k;

    for (i = 0; i < 32; i++)
        r[i] = cu_return_mem[i];
    return_clear();
    if (r[0] != 'C' || r[1] != 'U' || r[2] != 'R' || r[3] != 'T' || !r[4])
        return -1;
    h = (u32)r[28] << 24 | (u32)r[29] << 16 | (u32)r[30] << 8 | r[31];
    if (h != fnv(r, 28))
        return -1;
    for (i = 4; i < 28 && r[i]; i++)
        ;
    for (k = i; k < 28; k++)
        if (r[k])
            return -1;
    for (k = 0; k < addin_count; k++) {
        const char *n = addins[k]->fname;
        for (i = 0; n && n[i] && i < 24 && lower(n[i]) == lower(r[4 + i]); i++)
            ;
        if (n && !n[i] && i < 24 && !r[4 + i])
            return k;
    }
    return -1;
}

/* loader_main, after everything is closed: open the app; HOME's own checks apply */
void osapp_go(void)
{
    if (osapp_pos < 0)
        return;
    if (home_open(osapp_pos) == 0 && osapp_from[0])
        return_set(osapp_from);
    osapp_pos = -1;
}
