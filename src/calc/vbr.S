/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - FLASH1: the exception table an add-in runs under in flash mode.
 *
 * In flash mode the add-in is not copied to RAM: its code is the .g3a file in flash, in
 * 4 KiB blocks that the file system scatters (BFile_Block), so its pages are mapped on
 * demand. launch.c fills cu_ftable[] with one PTEL word per 4 KiB page of the add-in
 * (page i = virtual 0x00300000 + i*4K) and sets VBR to cu_vbr for the add-in's run.
 *
 *   VBR+0x400  TLB miss: an address in the add-in's pages is mapped from the table into
 *              the next slot of a round robin over UTLB entries 0..53 (URB is 54: 54..63
 *              stay the RAM, low and spare entries), then rte. Anything else goes on to
 *              the OS's own handler (cu_os_vbr + 0x400).
 *              FLASH2: the round robin replaces only a free entry or one of the add-in's
 *              own pages. The OS's handler refills its misses (user RAM, the stack) into
 *              0..53 too, and replacing those let an access with SR.BL = 1 miss: a CPU
 *              reset (cgemu, 13 Dec). Only when all 54 hold other mappings is the next one
 *              replaced anyway.
 *   VBR+0x100  every other exception: on to the OS's (cu_os_vbr + 0x100).
 *   VBR+0x600  interrupts: on to the OS's (cu_os_vbr + 0x600).
 *
 * gint saves the VBR it finds at start-up as the OS's and puts it back at every world
 * switch, so this table is also the one in force while the add-in's code runs under the
 * OS (gint's os calls and its callbacks): those misses are served here too.
 *
 * Exception context: SR.MD = SR.BL = SR.RB = 1. Only bank-1 r0..r7 are used: the OS's
 * handlers at +0x100/+0x400/+0x600 save the interrupted context's registers themselves
 * and treat bank 1 as scratch (OS 02.20 0x80021000, 0x80021300, 0x80021500). No stack.
 * Everything here and the variables are in P1 (the loader's RAM), never through the TLB.
 * The mapping never changes (a virtual page always means the same flash block), so a
 * stale ITLB entry for a replaced slot is still right. */

    .section .text.vbr, "ax"
    .balign 1024
    .global _cu_vbr
_cu_vbr:

    .org 0x100
.Lvbr_100:
    mov.l   .Lov1, r0
    mov.l   @r0, r0
    mov.w   .Lo100, r1
    add     r1, r0
    jmp     @r0
    nop
    .balign 4
.Lov1:   .long _cu_os_vbr
.Lo100:  .word 0x100

    .org 0x400
.Lvbr_400:
    mov.l   .Ltea, r1
    mov.l   @r1, r1             /* r1 = TEA */
    mov.l   .Lbase, r2
    mov     r1, r3
    sub     r2, r3              /* r3 = TEA - 0x00300000 (huge if below) */
    shlr8   r3
    shlr2   r3
    shlr2   r3                  /* r3 = page index */
    mov.l   .Lnpages, r2
    mov.l   @r2, r2
    cmp/hs  r2, r3              /* T = index >= pages (unsigned) */
    bt      .Lfwd400
    mov.l   .Ltable, r0
    mov.l   @r0, r0
    shll2   r3
    mov.l   @(r0, r3), r5       /* r5 = PTEL of the page */
    mov.l   .Lmask, r4
    and     r1, r4              /* r4 = PTEH = TEA's page, ASID 0 */
    /* slot = the first of cu_furc, cu_furc + 1, ... (0..53, wrapping) that is free or one of
       the add-in's pages; then cu_furc = slot + 1 */
    mov.l   .Lurc, r2
    mov.l   @r2, r3
    mov     #55, r1             /* r1 = looks left (TEA no longer needed) */
.Lpick:
    mov     #54, r6
    cmp/hs  r6, r3
    bf      2f
    mov     #0, r3
2:  dt      r1
    bt      .Ltake              /* all 54 hold other mappings: this one anyway */
    mov     r3, r6
    shll8   r6
    mov.l   .Lutlba, r7
    or      r7, r6
    mov.l   @r6, r6             /* UTLB address array: VPN | D | V | ASID */
    mov     r6, r0
    shlr8   r0
    tst     #1, r0
    bt      .Ltake              /* V = 0: free */
    mov.l   .Lmask, r7
    and     r7, r6
    mov.l   .Lbase, r7
    sub     r7, r6
    shlr8   r6
    shlr2   r6
    shlr2   r6                  /* (VPN - 0x00300000) / 4 KiB */
    mov.l   .Lnpages, r7
    mov.l   @r7, r7
    cmp/hs  r7, r6
    bf      .Ltake              /* one of the add-in's pages: ours to replace */
    bra     .Lpick
    add     #1, r3              /* someone else's mapping: keep it, look at the next */
.Ltake:
    mov     r3, r6
    add     #1, r6
    mov.l   r6, @r2
    mov.l   .Lmmucr, r2
    mov.l   @r2, r6
    mov.l   .Lurcmask, r7
    and     r7, r6
    shll8   r3
    shll2   r3                  /* slot << 10 */
    or      r3, r6
    mov.l   r6, @r2             /* MMUCR.URC = slot */
    mov.l   .Lp2, r2
    icbi    @r2                 /* barrier after an MMUCR write */
    mov.l   .Lpteh, r2
    mov.l   r4, @r2             /* PTEH */
    mov.l   r5, @(4, r2)        /* PTEL */
    ldtlb
    nop
    rte
    nop
.Lfwd400:
    mov.l   .Lov4, r0
    mov.l   @r0, r0
    mov.w   .Lo400, r1
    add     r1, r0
    jmp     @r0
    nop
    .balign 4
.Ltea:     .long 0xFF00000C
.Lbase:    .long 0x00300000
.Lnpages:  .long _cu_fpages
.Ltable:   .long _cu_ftable
.Lmask:    .long 0xFFFFF000
.Lurc:     .long _cu_furc
.Lmmucr:   .long 0xFF000010
.Lurcmask: .long ~(0x3F << 10)
.Lp2:      .long 0xA0000000
.Lpteh:    .long 0xFF000000
.Lutlba:   .long 0xF6000000
.Lov4:     .long _cu_os_vbr
.Lo400:    .word 0x400

    .org 0x600
.Lvbr_600:
    mov.l   .Lov6, r0
    mov.l   @r0, r0
    mov.w   .Lo600, r1
    add     r1, r0
    jmp     @r0
    nop
    .balign 4
.Lov6:   .long _cu_os_vbr
.Lo600:  .word 0x600

/* u32 cu_get_vbr(void), void cu_set_vbr(u32) */
    .balign 4
    .global _cu_get_vbr
_cu_get_vbr:
    rts
    stc     vbr, r0
    .global _cu_set_vbr
_cu_set_vbr:
    rts
    ldc     r4, vbr

/* FLASH3: int cu_fscall(fn, a, b, c): the add-in's storage call fn(a, b, c) (an OS BFile function that
 * writes: Create, Write, Close, Remove, Rename), then cu_flash_refresh() before anything goes back to
 * the add-in's code. A write can make the file system move other files' blocks, the add-in's own among
 * them (it rewrites a whole sector: cgemu, 13 Dec, 7 of 1136 pages of CG100+ moved by one save), and
 * the table must say where they are now before the next page is mapped. fn is called with the MMU as
 * it is (on: the add-in's buffers are virtual addresses), so not through os_wrap: tests/check-loader.py
 * knows this one. gint-cu (GINT_CU_FLASH) sends those calls here when the info list has tag 0x14. */
    .text
    .balign 4
    .global _cu_fscall
_cu_fscall:
    mov.l   r8, @-r15
    sts.l   pr, @-r15
    mov     r4, r0
    mov     r5, r4
    mov     r6, r5
    jsr     @r0                 /* fn(a, b, c) */
    mov     r7, r6
    mov     r0, r8              /* its value */
    mov.l   .Lrefresh, r0
    jsr     @r0                 /* the page table as the blocks are now */
    nop
    mov     r8, r0
    lds.l   @r15+, pr
    rts
    mov.l   @r15+, r8
    .balign 4
.Lrefresh: .long _cu_flash_refresh

/* FLASH3: void cu_tlb_drop(u32 pages): every UTLB and ITLB entry that maps one of the add-in's pages
 * (0x00300000 + pages * 4 KiB) made invalid, so the next access maps it from the table again. The
 * address arrays are written from P2 (SH-4: never from a cached area): it goes on at its own P2 copy.
 * r0..r7 only; pr kept in r5 across its two bsr. */
    .balign 4
    .global _cu_tlb_drop
_cu_tlb_drop:
    mova    .Ldrop, r0
    mov.l   .Lp2bit, r1
    or      r1, r0
    jmp     @r0
    nop
    .balign 4
.Ldrop:
    sts     pr, r5              /* (the two bsr below overwrite pr) */
    mov.l   .Ldbase, r6         /* r6 = first address */
    mov     r4, r7
    shll8   r7
    shll2   r7
    shll2   r7
    add     r6, r7              /* r7 = end */
    mov.l   .Ldutlb, r1
    mov     #64, r2
    bsr     .Ldarray
    nop
    mov.l   .Lditlb, r1
    mov     #4, r2
    bsr     .Ldarray
    nop
    lds     r5, pr
    nop
    rts
    nop
/* r1 = an address array, r2 = its entries */
.Ldarray:
    mov.l   @r1, r0
    mov.l   .Ldmask, r3
    and     r3, r0              /* VPN */
    cmp/hs  r6, r0
    bf      2f                  /* below the add-in */
    cmp/hs  r7, r0
    bt      2f                  /* above it */
    mov     #0, r0
    mov.l   r0, @r1             /* V = 0 */
2:  mov.w   .Ldstep, r3
    add     r3, r1
    dt      r2
    bf      .Ldarray
    rts
    nop
    .balign 4
.Lp2bit:  .long 0x20000000
.Ldbase:  .long 0x00300000
.Ldutlb:  .long 0xF6000000
.Lditlb:  .long 0xF2000000
.Ldmask:  .long 0xFFFFF000
.Ldstep:  .word 0x100

    .section .data
    .balign 4
    .global _cu_os_vbr, _cu_ftable, _cu_fpages, _cu_furc
_cu_os_vbr: .long 0
_cu_ftable: .long 0
_cu_fpages: .long 0
_cu_furc:   .long 0
