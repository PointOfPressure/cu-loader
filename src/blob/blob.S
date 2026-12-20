/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked - hook blob, placed in the OS image at file offset 0xB00000 and run
 * from flash at 0xA0B00000 (uncached). The patched HOME key dispatcher jumps here
 * with the key code in r5; r2 is scratch. Position-independent.
 *
 * Assemble with --defsym for the image's version:
 *   TARGET_X, TARGET_Y            where the stock code goes on a match / no match
 *   OPEN, CLOSE, SIZE, READ       BFile_Open, BFile_Close, BFile_Size, BFile_Read
 *
 * TOOLS and the start event always open the loader, in every mode.
 *
 * V1HOOKS: the event 0x75F7 is not a key: the OS start hook (hooks.S, id 2) posts it
 * to HOME at an OS start when CUHOOKS.BIN asks. It runs mpm.bin like TOOLS, with r4 =
 * 'CUPW' (the loader's power-on start, no menu: poweron.c); TOOLS passes r4 = 0. Then,
 * as for TOOLS, Y with the event (HOME has no use for it).
 */
    .text
    .global blob
blob:
    mov.w   .Lk71, r2
    cmp/eq  r2, r5
    bt      .Lto_x
    mov.w   .Lk72, r2
    cmp/eq  r2, r5
    bt      .Lto_x
    mov.w   .Lk74, r2               /* TOOLS on HOME */
    cmp/eq  r2, r5
    bt      .Ltools
    mov.w   .Lkpw, r2               /* V1HOOKS: the start hook's event */
    cmp/eq  r2, r5
    bf      .Lto_y
.Ltools:
    /* TOOLS: keep every register as it was, run the loader */
    mov.l   r0, @-r15
    mov.l   r1, @-r15
    mov.l   r2, @-r15
    mov.l   r3, @-r15
    mov.l   r4, @-r15
    mov.l   r5, @-r15
    mov.l   r6, @-r15
    mov.l   r7, @-r15
    sts.l   pr, @-r15
    sts.l   mach, @-r15
    sts.l   macl, @-r15
    stc.l   gbr, @-r15
    mov.l   @(24,r15), r5           /* the key as it came (saved above) */
    mov.w   .Lkpw, r2
    cmp/eq  r2, r5
    mov     #0, r4                  /* TOOLS: the menu */
    bf      3f
    mov.l   .Lmagic, r4             /* the start hook's event: the power-on start */
3:  bsr     launch
    nop
.Lrestore:
    ldc.l   @r15+, gbr
    lds.l   @r15+, macl
    lds.l   @r15+, mach
    lds.l   @r15+, pr
    mov.l   @r15+, r7
    mov.l   @r15+, r6
    mov.l   @r15+, r5
    mov.l   @r15+, r4
    mov.l   @r15+, r3
    mov.l   @r15+, r2
    mov.l   @r15+, r1
    mov.l   @r15+, r0
.Lto_y:
    mov.l   .Ly, r2
    jmp     @r2
    nop
.Lto_x:
    mov.l   .Lx, r2
    jmp     @r2
    nop

/* Read \\fls0\mpm.bin (1 to 64 KiB) to 0x8C700000 and call it. The file keeps the
 * old name mpm.bin on purpose, so existing installs keep working. */
launch:                             /* r4: what the loader gets in r4 */
    mov.l   r8, @-r15
    mov.l   r9, @-r15
    mov.l   r10, @-r15
    mov.l   r11, @-r15
    mov     r4, r11
    sts.l   pr, @-r15
    /* BFile must not be handed a pointer into flash: copy the path to the
     * stack (15 u16 = 30 bytes, 32 reserved) and pass that. */
    add     #-32, r15
    mova    .Lpath, r0
    mov     r0, r1
    mov     r15, r2
    mov     #15, r3
2:  mov.w   @r1+, r0
    mov.w   r0, @r2
    dt      r3
    bf.s    2b
    add     #2, r2
    mov     r15, r4
    mov     #1, r5                  /* read only */
    mov.l   .Lopen, r0
    jsr     @r0
    nop
    cmp/pz  r0
    bf      .Lret
    mov     r0, r8                  /* fd */
    mov     #0, r10                 /* 1 once the whole file is read */
    mov     r8, r4
    mov.l   .Lsize, r0
    jsr     @r0
    nop
    mov     r0, r9                  /* size */
    cmp/pl  r9
    bf      .Lclose
    mov.l   .L64k, r1
    cmp/gt  r1, r9                  /* size > 0x10000 ? */
    bt      .Lclose
    mov     r8, r4
    mov.l   .Ldest, r5
    mov     r9, r6
    mov     #0, r7                  /* pos 0 */
    mov.l   .Lread, r0
    jsr     @r0
    nop
    cmp/eq  r0, r9
    movt    r10
.Lclose:
    mov     r8, r4
    mov.l   .Lclosef, r0
    jsr     @r0
    nop
    tst     r10, r10
    bt      .Lret
    mov.l   .Ldest, r4              /* write back + invalidate each 32-byte line */
    mov     r4, r1
    add     r9, r1
1:  ocbwb   @r4
    icbi    @r4
    add     #32, r4
    cmp/hs  r1, r4
    bf      1b
    synco
    mov.l   .Ldest, r0
    jsr     @r0
    mov     r11, r4
.Lret:
    add     #32, r15
    lds.l   @r15+, pr
    mov.l   @r15+, r11
    mov.l   @r15+, r10
    mov.l   @r15+, r9
    rts
    mov.l   @r15+, r8

    .align 2
.Lk71:  .short 0x7571
.Lk72:  .short 0x7572
.Lk74:  .short 0x7574
.Lkpw:  .short 0x75F7           /* V1HOOKS: the start hook's event (hooks.S) */
    .align 2
.Lmagic: .long 0x43555057        /* 'CUPW': the loader's power-on start */
.Lx:     .long TARGET_X
.Ly:     .long TARGET_Y
.Lopen:  .long OPEN
.Lclosef: .long CLOSE
.Lsize:  .long SIZE
.Lread:  .long READ
.Ldest:  .long 0x8C700000
.L64k:   .long 0x10000
.Lpath:  /* \\fls0\mpm.bin in UTF-16 */
    .short 0x5C, 0x5C, 0x66, 0x6C, 0x73, 0x30, 0x5C
    .short 0x6D, 0x70, 0x6D, 0x2E, 0x62, 0x69, 0x6E, 0
