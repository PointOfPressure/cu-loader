/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - V1HOOKS: the power-on start ("Start in CG100+").
 *
 * At an OS start (a battery change, a reset, the restart after a long off) the OS
 * image's start hook (src/blob/hooks.S, id 2) posts the event POWERON_KEY to HOME
 * when \\fls0\CUHOOKS.BIN asks for it; HOME's key loop hands it to the TOOLS blob,
 * which runs this loader with r4 = POWERON_MAGIC. Then, instead of the menu:
 * \\fls0\CUSTART.BIN, exactly 32 bytes, "CUSTART1" and the add-in's file name
 * (NUL-padded, at most 23 characters), names the add-in to start. It is started
 * once, with the info list's tag 0x20 = 1 ("started at power-on": CG100+ plays its
 * boot picture), as from the menu otherwise (its exit codes 3 and 0x40+n too).
 * Anything else (no file, another size, a bad magic, a name not in the list, a
 * read error) is a normal start: back to HOME at once, nothing drawn. An add-in
 * that cannot be started is also left quietly (its error shows when it is started
 * from the menu). The loader checks no mode: it starts the same in Exam Mode. */
#include "loader.h"
#include "os.h"
#include "util.h"

static const u16 start_path[] = {
    '\\', '\\', 'f', 'l', 's', '0', '\\', 'C', 'U', 'S', 'T', 'A', 'R', 'T', '.', 'B', 'I', 'N', 0
};

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int same_name(const char *a, const char *b)
{
    while (*a && lower(*a) == lower(*b)) {
        a++;
        b++;
    }
    return !*a && !*b;
}

/* The add-in CUSTART.BIN names, as an index in addins[] (after scan_addins), or -1. */
int poweron_pick(void)
{
    u8 buf[33];
    char name[25];
    int fd, size, rc, i;

    fd = BFile_Open(start_path, 1);
    if (fd < 0)
        return -1;
    size = BFile_Size(fd);
    rc = size == 32 ? BFile_Read(fd, buf, 32, 0) : -1;
    BFile_Close(fd);
    if (rc != 32)
        return -1;
    for (i = 0; i < 8; i++)
        if (buf[i] != (u8)"CUSTART1"[i])
            return -1;
    for (i = 0; i < 24 && buf[8 + i]; i++)
        name[i] = (char)buf[8 + i];
    if (i == 0 || i == 24)
        return -1;                      /* empty, or no NUL in its 24 bytes */
    name[i] = 0;
    for (; i < 24; i++)
        if (buf[8 + i])
            return -1;                  /* not NUL-padded */
    scan_addins();
    for (i = 0; i < addin_count; i++)
        if (addins[i]->fname && same_name(addins[i]->fname, name))
            return i;
    return -1;
}

void poweron_run(void)
{
    int i;

    return_clear();                     /* V1OSAPP: a return record from before the restart means nothing */
    i = poweron_pick();

    if (i < 0)
        return;
    /* black while it loads (CG100+'s start picture begins on black): HOME, drawn just
       before its key loop handed over the start event, stays up only a moment */
    fill(0, 0, 383, 215, C_BLACK);
    Bdisp_PutDisp_DD();
    launch_tag = 1;
    launch(i);
    launch_tag = 0;
    fail_set = 0;
}
