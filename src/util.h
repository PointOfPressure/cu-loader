/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - tiny helpers (no C library). */
#ifndef CU_UTIL_H
#define CU_UTIL_H

#include "types.h"

void mem_set(void *d, int c, unsigned long n);
void mem_copy(void *d, const void *s, unsigned long n);
int str_len(const char *s);
/* Append s to dst (capacity cap including the final 0); returns dst. */
char *str_cat(char *dst, const char *s, int cap);
/* Decimal text of v into buf (at least 12 bytes); returns buf. */
char *int_str(int v, char *buf);

#endif
