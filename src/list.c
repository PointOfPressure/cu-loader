/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - finding add-ins in the storage and reading their headers. */
#include "loader.h"
#include "os.h"
#include "util.h"

#define FOUND_LEN 0x10B

struct addin *addins[MAX_ADDINS];
int addin_count;
int scan_rc;

static const char folder[] = "\\\\fls0\\";

static void to_u16(u16 *d, const char *s)
{
    while (*s)
        *d++ = (u8)*s++;
    *d = 0;
}

/* Copy n header bytes as a string: stop at 0, keep the rest zero. */
static void copy_field(char *d, const u8 *s, int n)
{
    int i;
    for (i = 0; i < n && s[i]; i++)
        d[i] = (char)s[i];
    d[i] = 0;
}

int read_header(struct addin *a)
{
    void *p;
    int fd, rc, k, n;

    a->name[0] = a->ver[0] = a->date[0] = 0;
    fd = BFile_Open(a->path, 1);
    if (fd < 0)
        return a->err = fd;
    rc = BFile_Block(fd, 0, &p);
    if (rc >= 0) {
        const u8 *h = p;
        copy_field(a->name, h + 0x40, 16);
        n = str_len(a->name);
        while (n > 0 && a->name[n - 1] == ' ')
            a->name[--n] = 0;
        copy_field(a->ver, h + 0x130, 10);
        copy_field(a->date, h + 0x13C, 14);
        for (k = 0; k < 6 && rc >= 0; k++) {
            rc = BFile_Block(fd, 0x1000 * (k + 1), &p);
            a->icon[k] = p;
        }
    }
    BFile_Close(fd);
    if (rc < 0) {
        a->name[0] = a->ver[0] = a->date[0] = 0;
        return a->err = rc;
    }
    return a->err = 0;
}

const char *display_name(const struct addin *a)
{
    if (a->err == 0 && a->name[0])
        return a->name;
    return a->fname;
}

void free_addins(void)
{
    while (addin_count > 0)
        free(addins[--addin_count]);
}

static int add(const u16 *found, const FileInfo *info)
{
    struct addin *a;
    int len = 0, plen, i;
    char *s;

    while (len < FOUND_LEN - 1 && found[len])
        len++;
    plen = 7 + len;                      /* "\\fls0\" + name */
    a = malloc(sizeof(*a) + 2 * (plen + 1) + len + 1);
    if (!a)
        return -1;
    mem_set(a, 0, sizeof(*a));
    to_u16(a->path, folder);
    for (i = 0; i < len; i++)
        a->path[7 + i] = found[i];
    a->path[plen] = 0;
    s = (char *)(a->path + plen + 1);
    BFile_NameToStr_ncpy(s, found, len + 1);
    for (i = 0; i < len; i++)
        if ((u8)s[i] == 0xFF)
            s[i] = 0;
    s[len] = 0;
    a->fname = s;
    a->size = info->file_size;
    read_header(a);
    addins[addin_count++] = a;
    return 0;
}

void scan_addins(void)
{
    static u16 found[FOUND_LEN];
    static FileInfo info;
    u16 pattern[16];
    int h = 0, rc, open;

    free_addins();
    scan_rc = 0;
    to_u16(pattern, "\\\\fls0\\*.g3a");
    rc = BFile_FindFirst(pattern, &h, found, &info);
    open = rc == 0 || rc == -1;          /* a handle exists, close it later */
    while (rc == 0) {
        if (info.type != 0 && info.file_size >= G3A_HEADER + 2) {
            if (addin_count >= MAX_ADDINS || add(found, &info) < 0)
                break;
        }
        rc = BFile_FindNext(h, found, &info);
    }
    if (rc != 0 && rc != -1 && rc != -16)
        scan_rc = rc;
    if (open)
        BFile_FindClose(h);
}
