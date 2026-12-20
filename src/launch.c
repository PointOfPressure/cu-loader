/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - loading an add-in into RAM, mapping it and running it. */
#include "loader.h"
#include "os.h"
#include "util.h"

int fail_set, fail_code;
char fail_name[64];

/* Tag/value list handed to the add-in. This exact list (with the 'MPM0' signature
 * in r4, see start.S) is the add-in ABI that existing add-ins expect. FLASH1: in flash
 * mode it has two more pairs (0x12 the page table, 0x13 its number of pages); gint reads
 * only tags 0x10/0x11 and skips the others. FLASH3: and 0x14, cu_fscall (vbr.S): the
 * add-in's storage writes go through it so the table follows blocks the write moved. */
static u32 info[24];
int launch_tag;     /* V1HOOKS: 1 while poweron.c starts an add-in: tag 0x20 = 1 */

/* FLASH3: the add-in run from flash (its path and code size), for cu_flash_refresh */
static const u16 *run_path;
static int run_size;

u32 code_address(u32 code_size)
{
    return (LOADER_BASE - code_size) & ~0xFFFFu;
}

/* The list's optional tags from info[i] on, then its end: 0x20 = 1 while poweron.c
 * starts the add-in (V1HOOKS); 0x21 = the hand-over request's address when this OS's
 * HOME is known (V1OSAPP, osapp.c). The request is cleared before every start. */
static void info_tail(int i)
{
    if (launch_tag) {
        info[i++] = 0x20; info[i++] = 1;
    }
    mem_set(osapp_req, 0, OSAPP_REQ);
    if (home_known()) {
        info[i++] = OSAPP_TAG; info[i++] = (u32)(uptr)osapp_req;
    }
    info[i] = 0;
}

#define PTEL_64K 0x1EC   /* V | SZ1 | PR=3 | C | D */
#define PTEL_4K  0x17C   /* V | SZ0 | PR=3 | C | D */

/* V1HW: the user RAM and the first free area are exactly as before (SPEC "Launching an
 * add-in"): eight 64 KiB pages at 0x8C160000, free RAM from 0x8C200000. Add-ins rely on both
 * (gpSP/Gba/MarioKart use 0x8C200000 up as their ROM buffer, JTMM names 0x8C160000, KhiCAS
 * links data at 0x8C2xxxxx), so neither moves. A gint-cu v1hw add-in linked past 512 KiB moves
 * its own user RAM to a 1 MiB page at the start of its free RAM (gint-cu src/kernel/start.c).
 * What V1HW adds is a second tag 0x10/0x11 pair in flash mode: the part of the page table's
 * 64 KiB that this add-in's table does not use (NOTES.md "V1HW: RAM"). */
static int info_ram(int n, u32 lo, u32 hi)
{
    if (hi > lo) {
        info[n++] = 0x10; info[n++] = lo;
        info[n++] = 0x11; info[n++] = hi;
    }
    return n;
}

/* Map the code at addr (size bytes), run it, return its exit code. MMU is left on. */
int run_code(u32 addr, u32 size)
{
    int i;

    tlb_invalidate();
    mmu_on();
    for (i = 0; i < 55; i++)
        tlb_write(i, ADDIN_VADDR + i * 0x10000u,
                  ((addr + i * 0x10000u) & 0x1FFFFFFF) | PTEL_64K);
    for (i = 0; i < 8; i++)
        tlb_write(55 + i, 0x08100000u + i * 0x10000u,
                  ((ADDIN_RAM + i * 0x10000u) & 0x1FFFFFFF) | PTEL_64K);
    tlb_write(63, 0, PTEL_4K);
    tlb_done();

    info[0] = 1;  info[1] = 1;           /* format version 1 */
    info[2] = 0x10; info[3] = 0x8C200000; /* free RAM start */
    info[4] = 0x11; info[5] = addr;       /* free RAM end */
    info_tail(6);
    /* OCI drops dirty operand-cache lines, so write back the code, the info list and the
       (cleared) hand-over request */
    cache_writeback(addr, size);
    cache_writeback((u32)(uptr)info, sizeof(info));
    cache_writeback((u32)(uptr)osapp_req, OSAPP_REQ);
    cache_invalidate_all();
    return addin_call(ADDIN_VADDR, info);
}

/* FLASH1: run an add-in too big for RAM from flash. cu_ftable holds one PTEL word per
 * 4 KiB page of its code (filled by start()); the add-in runs under cu_vbr (vbr.S),
 * whose TLB-miss handler maps those pages on demand. Its free RAM is then everything
 * from 0x8C200000 to the table (about 5.9 MiB instead of the RAM a copy leaves; V1HW: and the
 * table's unused tail). */
extern char cu_vbr[];
extern u32 cu_os_vbr, cu_ftable, cu_fpages, cu_furc;
extern char cu_fscall[];
void cu_tlb_drop(u32 pages);
u32 cu_get_vbr(void);
void cu_set_vbr(u32 vbr);

int run_flash(u32 pages)
{
    int i, n, rc;

    tlb_invalidate();
    mmu_on();
    for (i = 0; i < 8; i++)
        tlb_write(55 + i, 0x08100000u + i * 0x10000u,
                  ((ADDIN_RAM + i * 0x10000u) & 0x1FFFFFFF) | PTEL_64K);
    tlb_write(63, 0, PTEL_4K);
    tlb_done();

    info[0] = 1;  info[1] = 1;               /* format version 1 */
    n = info_ram(2, 0x8C200000u, FTABLE);    /* free RAM: from 0x8C200000 to the page table */
    n = info_ram(n, (FTABLE + pages * 4 + 31) & ~31u, LOADER_BASE);  /* the table's unused tail (V1HW) */
    info[n++] = 0x12; info[n++] = FTABLE;    /* the page table (P1), one PTEL per 4 KiB */
    info[n++] = 0x13; info[n++] = pages;     /* its number of pages */
    info[n++] = 0x14; info[n++] = (u32)(uptr)cu_fscall;  /* FLASH3: its storage writes go here */
    info_tail(n);
    cu_ftable = FTABLE;
    cu_fpages = pages;
    cu_furc = 0;
    cache_writeback(FTABLE, pages * 4);
    cache_writeback((u32)(uptr)info, sizeof(info));
    cache_writeback((u32)(uptr)osapp_req, OSAPP_REQ);
    cache_writeback((u32)(uptr)&cu_os_vbr, 16);
    cache_invalidate_all();
    cu_os_vbr = cu_get_vbr();
    cache_writeback((u32)(uptr)&cu_os_vbr, 4);
    cu_set_vbr((u32)(uptr)cu_vbr);
    rc = addin_call(ADDIN_VADDR, info);
    cu_set_vbr(cu_os_vbr);
    return rc;
}

/* FLASH1: the PTEL words of an add-in's code in flash, from its 4 KiB blocks. Returns the
 * number of pages, or a negative error (BFile_Block's, or ERR_TOO_BIG). */
static int flash_table(int fd, int size)
{
    u32 *t = cu_ftable_mem;
    int pages = (size + 0xFFF) >> 12, j, rc;
    void *p;

    if (pages > FTABLE_MAX)
        return ERR_TOO_BIG;
    for (j = 0; j < pages; j++) {
        p = 0;
        rc = BFile_Block(fd, G3A_HEADER + j * 0x1000, &p);
        if (rc < 0)
            return rc;
        if (!p)
            return -1;
        t[j] = ((u32)(uptr)p & 0x1FFFFFFF) | PTEL_4K;
    }
    return pages;
}

/* FLASH3: after a storage write (cu_fscall, in the add-in's run), the table from the file's blocks as
 * they are now, then the add-in's TLB entries dropped so the pages are mapped from it again. If the
 * file can't be opened or a block is missing the table stays as it was. */
void cu_flash_refresh(void)
{
    int fd;

    if (!run_path || !cu_fpages)
        return;
    fd = BFile_Open(run_path, 1);
    if (fd < 0)
        return;
    flash_table(fd, run_size);
    BFile_Close(fd);
    cache_writeback(FTABLE, cu_fpages * 4);
    cu_tlb_drop(cu_fpages);
}

/* Steps 1-6 for one add-in. Returns 1 and its exit code, or 0 and an error code. */
static int start(const struct addin *a, int *code)
{
    int fd, size, rc;
    u32 addr;

    fd = BFile_Open(a->path, 1);
    if (fd < 0) {
        *code = fd;
        return 0;
    }
    size = BFile_Size(fd);
    if (size < G3A_HEADER + 2) {
        BFile_Close(fd);
        *code = size < 0 ? size : -1;
        return 0;
    }
    size -= G3A_HEADER;
    if (size > CODE_MAX) {                 /* FLASH1: too big for RAM: run it from flash */
        int pages = flash_table(fd, size);
        BFile_Close(fd);                   /* (block pointers stay valid until storage is written:
                                              FLASH3, cu_fscall refreshes them after each write) */
        run_path = a->path;
        run_size = size;
        if (pages < 0) {
            *code = pages;
            return 0;
        }
        *code = run_flash((u32)pages);
        return 1;
    }
    addr = code_address((u32)size);
    rc = BFile_Read(fd, (void *)(uptr)addr, size, G3A_HEADER);
    BFile_Close(fd);
    if (rc != size) {
        *code = rc;
        return 0;
    }
    *code = run_code(addr, (u32)size);
    return 1;
}

void launch(int idx)
{
    int cur = idx, home = -1, code, again = 0;

    fail_set = 0;
    for (;;) {
        if (again) {
            mmu_off();
            read_header(addins[cur]);
        }
        again = 1;
        if (!start(addins[cur], &code)) {
            fail_set = 1;
            fail_code = code;
            fail_name[0] = 0;
            str_cat(fail_name, display_name(addins[cur]), sizeof(fail_name));
            break;
        }
        if (code == 3)                              /* replaced itself */
            continue;
        if (code == OSAPP_EXIT && osapp_exit(addins[cur]))
            break;                                  /* V1OSAPP: Casio's app, now (loader_main) */
        if (code >= 0x40 && code - 0x40 < addin_count) {
            home = cur;                             /* come back here afterwards */
            cur = code - 0x40;
            continue;
        }
        if (home >= 0 && cur != home) {
            cur = home;
            continue;
        }
        break;
    }
    mmu_off();
    DrawFrameC3(0);
}

void show_failure(void)
{
    char l1[80], l2[24];

    l1[0] = 0;
    str_cat(l1, "Can't start ", sizeof(l1));
    str_cat(l1, fail_name, sizeof(l1));
    if (fail_code == ERR_TOO_BIG) {
        l2[0] = 0;
        str_cat(l2, "It's too big", sizeof(l2));
    } else {
        l2[0] = 0;
        str_cat(l2, "Error ", sizeof(l2));
        int_str(fail_code, l2 + 6);
    }
    draw_box(l1, l2, 1);
}

/* USB load (SETTINGS) */

static void usb_cancel(void)
{
    USB_ForceClose(1);
    while (key_ac_down())
        OS_InnerWait_ms(25);
}

/* Receive n bytes. Returns 0, or 1 when cancelled with AC. */
static int usb_recv(u8 *buf, int n)
{
    short got;

    while (n > 0) {
        while (!USB_PollRX()) {
            if (key_ac_down()) {
                usb_cancel();
                return 1;
            }
            OS_InnerWait_ms(25);
        }
        got = 0;
        USB_Read(buf, n < 256 ? n : 256, &got);
        if (got > 0) {
            buf += got;
            n -= got;
        }
    }
    return 0;
}

void usb_screen(int cursor, int scroll)
{
    draw_menu(cursor, scroll);
    draw_box("Send the add-in over USB", "AC: Cancel", 0);
}

void usb_load(int cursor, int scroll)
{
    u8 hdr[4];
    u32 size, addr;

    usb_screen(cursor, scroll);
    Bdisp_PutDisp_DD();
    while (USB_Open(0x20) == 5) {
        if (key_ac_down()) {
            usb_cancel();
            return;
        }
        OS_InnerWait_ms(25);
    }
    USB_ClearRX();
    USB_Write((const u8 *)"USB loader ready", 17);
    if (usb_recv(hdr, 4))
        return;
    size = (u32)hdr[0] << 24 | (u32)hdr[1] << 16 | (u32)hdr[2] << 8 | hdr[3];
    if (size == 0 || size > CODE_MAX) {
        USB_ForceClose(1);
        return;
    }
    addr = code_address(size);
    if (usb_recv((u8 *)(uptr)addr, (int)size))
        return;
    USB_ForceClose(1);
    run_code(addr, size);                 /* exit code ignored */
    mmu_off();
    DrawFrameC3(0);
}
