/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - shared state and functions (calculator and host). */
#ifndef CU_LOADER_H
#define CU_LOADER_H

#include "types.h"

#define MAX_ADDINS   256
#define G3A_HEADER   0x7000
#define LOADER_BASE  0x8C7F0000u   /* where the loader runs */
#define CODE_MAX     0x370000      /* 55 pages of 64 KiB: more runs from flash (FLASH1) */
#define FTABLE       0x8C7E0000u   /* FLASH1: flash mode's page table, under the loader */
#define FTABLE_MAX   0x4000        /* 64 KiB of PTEL words: 16384 pages, 64 MiB of add-in */
#define ADDIN_RAM    0x8C160000u   /* 512 KiB, mapped at 0x08100000 */
#define ADDIN_VADDR  0x00300000u
#define ERR_TOO_BIG  (-1001)

/* CASIO's Exam Mode record log (exam.c, NOTES.md), the same in OS 02.00 and 02.20 */
#define EXAM_LOG     0xA0B20000u
#define EXAM_SLOTS   0x800
#define EXAM_SLOT    64
#define EXAM_OFF     0
#define EXAM_ON      1
#define EXAM_UNKNOWN 2
int exam_state(const u8 *log);

struct addin {
    u32 size;               /* file size */
    int err;                /* 0, or why the header could not be read */
    const u8 *icon[6];      /* 0x1000..0x3000 unselected, 0x4000..0x6000 selected */
    char name[17];          /* trimmed name from the header ("" if none) */
    char ver[11];
    char date[15];
    char *fname;            /* ASCII file name, no folder */
    u16 path[1];            /* UTF-16 full path, allocated longer */
};

/* list.c */
extern struct addin *addins[MAX_ADDINS];
extern int addin_count;
extern int scan_rc;          /* storage error during the last scan, or 0 */
void scan_addins(void);
void free_addins(void);
int read_header(struct addin *a);
const char *display_name(const struct addin *a);

/* nav.c */
int nav_move(int n, int cursor, int key);
int nav_scroll(int cursor, int scroll);

/* draw.c */
#define C_BLACK 0x0000
#define C_WHITE 0xFFFF
#define C_RED   0xF800
#define C_GREY  0xCE79
#define C_DIM   0x8410
void fill(int x0, int y0, int x1, int y1, int c);
void status_bar(const char *title);
void draw_menu(int cursor, int scroll);
void draw_box(const char *l1, const char *l2, int sign);
void draw_details(const struct addin *a);

/* launch.c */
extern int fail_set, fail_code;
extern char fail_name[64];
u32 code_address(u32 code_size);
int run_code(u32 addr, u32 size);
int run_flash(u32 pages);
extern u32 *const cu_ftable_mem;   /* FLASH1: FTABLE on the calculator, an array on the host */
void launch(int idx);
void usb_screen(int cursor, int scroll);
void usb_load(int cursor, int scroll);
void show_failure(void);

/* menu.c */
void menu_run(void);

/* osapp.c (V1OSAPP): an add-in hands over to one of Casio's apps (tag 0x21, exit code
   OSAPP_EXIT), and the return record that brings TOOLS back to it */
#define OSAPP_EXIT  (-0x4F)           /* gint keeps main()'s value as an int8_t: -79 ('O'), never 3 or 0x40+n */
#define OSAPP_TAG   0x21
#define OSAPP_REQ   16
#define RETURN_REC  0xAC7FFFE0u       /* 32 bytes, P2: the top of the loader's 64 KiB */
extern char osapp_req[OSAPP_REQ];
extern int osapp_pos;
extern u8 *const cu_return_mem;
void osapp_reset(void);
int osapp_take(void);
int osapp_exit(const struct addin *a);
void osapp_go(void);
int return_pick(void);
void return_clear(void);

/* poweron.c (V1HOOKS): the TOOLS blob runs the loader with r4 = POWERON_MAGIC for
   the start hook's event; the loader then starts CUSTART.BIN's add-in, no menu */
#define POWERON_MAGIC 0x43555057u     /* 'CUPW' */
extern int launch_tag;                /* 1: the info list carries 0x20 = 1 */
int poweron_pick(void);
void poweron_run(void);

#endif
