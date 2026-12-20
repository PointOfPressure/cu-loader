/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - tiny helpers (no C library). */
#include "util.h"

void mem_set(void *d, int c, unsigned long n)
{
    u8 *p = d;
    while (n--)
        *p++ = (u8)c;
}

void mem_copy(void *d, const void *s, unsigned long n)
{
    u8 *p = d;
    const u8 *q = s;
    while (n--)
        *p++ = *q++;
}

int str_len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

char *str_cat(char *dst, const char *s, int cap)
{
    int n = str_len(dst);
    while (*s && n < cap - 1)
        dst[n++] = *s++;
    dst[n] = 0;
    return dst;
}

char *int_str(int v, char *buf)
{
    char tmp[12];
    int n = 0, i = 0;
    unsigned int u = v < 0 ? 0u - (unsigned int)v : (unsigned int)v;

    do {
        tmp[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (v < 0)
        buf[i++] = '-';
    while (n)
        buf[i++] = tmp[--n];
    buf[i] = 0;
    return buf;
}
