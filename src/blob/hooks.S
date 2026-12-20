/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked - OS hooks (layout 1). Placed in the OS image at file offset 0xB01000
 * and run from flash at 0xA0B01000 (uncached). Position-independent code; the table
 * holds absolute addresses made from BASE.
 *
 * Assemble with --defsym for the image's version:
 *   BASE                 0xA0B01000 (where this lands)
 *   OS_TAG               0x0220 or 0x0200
 *   POWEROFF             the OS's PowerOff(r4: 1 = with its off message, 0 = without)
 *   SITE_KEY, SITE_AUTO  the literal words make-os points here: GetKey's SHIFT AC call
 *                        and the key loop's Auto Power Off call (both PowerOff(1))
 *   OPEN, CLOSE, READ    BFile_Open, BFile_Close, BFile_Read
 *   SPUINIT, SPUALLOC    the OS's off message's own scratch: SPU RAM on and cleared,
 *                        then a block of it (PowerOff(1) does exactly these two calls)
 *   LV_APPLIED, LV_USER  the backlight level bytes (applied now, the user's setting)
 *   START, SITE_START    V1HOOKS: the OS start-up's routine called once the main loop's
 *                        setjmp returns (r4 = its value), and the literal word holding it
 *   START_FLAG           the byte the OS stores in that call's delay slot: 0 from the
 *                        start-up, 1 from the error-recovery setjmp (02.00 shares the word)
 *   POST                 the OS's key event poster (r4 code, r5 0), as GetKey uses it
 *
 * THE TABLE (fixed: later hooks go in free slots; nothing in it ever moves)
 *   +0   'CUHK'
 *   +4   u16 layout (1), u16 slots (16)
 *   +8   u32 OS tag (0x0220 / 0x0200)
 *   +12  u32 offset of the hook file's name (UTF-16) from the table
 *   +16  16 slots of 16 bytes: u16 id (0xFFFF: free), u16 flags,
 *        u32 site (the patched literal word), u32 stock (its stock value),
 *        u32 entry (what the word holds now)
 *   Ids: 1 = power-off (flags: 0 SHIFT AC in GetKey, 1 Auto Power Off);
 *        2 = start (V1HOOKS; the OS start-up's call after its main setjmp).
 *
 * THE HOOK FILE (\\fls0\CUHOOKS.BIN, written by an add-in such as CG100+; no file: stock)
 *   +0   'CUHF', u16 layout (1), u16 n (1..8), u32 0, u32 0
 *   +16  n entries of 32 bytes: u16 id, u16 flags, u32 offset, u32 size, u32 link,
 *        u32 entry, u32 sum (FNV-1a 32 of the size bytes at offset), 8 bytes 0
 *   A payload is linked at its link address and called there with r4 = the context
 *   below; it returns an action in r0.
 *
 * POWER-OFF (id 1). Only PowerOff(1) is ever hooked; the stock call is taken, every
 * register as it was, when: r4 is not 1, the calculator is on external power (a cable:
 * no file is opened then), there is no file, or any check fails.
 * Otherwise, the scratch the OS's own off message uses at this moment:
 *   - SPUINIT(1), SPUALLOC(0x23800) and the OS's VRAM (0xAC000000, 0x28800 bytes) kept
 *     in the same four places as the message keeps it (that block, XRAM 0xE5007000,
 *     YRAM 0xE5017000, ILRAM 0xE5200000). The stock off overwrites all of them;
 *   - the payload is read into the VRAM's memory (link must be its P1 address,
 *     0x8C000000, and it must fit in 0x28800 bytes with what it needs), the file is
 *     closed, every interrupt is masked (SR.IMASK 15: no OS timer may draw into the
 *     VRAM's memory under it), its sum checked and it is called through P1 (operand
 *     cache purged first, instruction cache invalidated); SR comes back after it.
 *     Context (r4): u32 32, u16 abi 1, u16 id 1, u32 site flags, u32 OS tag, u32 r4
 *     as given, u32 area start (the link address), u32 area end, u32 payload size.
 *     The payload may use the whole area past its own bytes, and its stack (r15);
 *   - after it: the cache purged again, the VRAM put back exactly, then
 *     r0 = 0: PowerOff(0), the same off without the message (the payload showed its
 *     own picture); the backlight's applied level is first set to the user's (PowerOff(0)
 *     copies applied to user: after a dim it would keep the dim level);
 *     any other r0: PowerOff(1), the stock off.
 *
 * START (id 2, V1HOOKS). The OS start-up (02.20 0x803A3F18) sets the main loop's
 * setjmp, then calls START(its value) once before the endless app loop; a longjmp
 * back (HOME from an app: 2, the error recovery: 1) calls it again. The hook calls
 * START exactly as the OS did (r4-r7 as given) and returns its r0; only when the
 * value was 0 (this start) and START_FLAG is 0 (the start-up's call, not the
 * recovery's), on batteries (in Exam Mode too: it asks no mode), and with a CUHOOKS.BIN that has an
 * entry with id 2 (its other fields unused), it then posts the event 0x75F7 to the
 * OS's key queue (POST, as GetKey posts its events). HOME's key loop hands it to
 * the TOOLS blob (blob.S), which runs the loader's power-on start (CUSTART.BIN's
 * add-in, no menu). Nothing else: no file left open, r8-r15 kept. */
    .text
    .global hooks
hooks:
    .ascii  "CUHK"
    .short  1, 16
    .long   OS_TAG
    .long   .Lname - hooks
    /* slot 0: power-off, SHIFT AC (GetKey) */
    .short  1, 0
    .long   SITE_KEY, POWEROFF, BASE + (off_key - hooks)
    /* slot 1: power-off, Auto Power Off */
    .short  1, 1
    .long   SITE_AUTO, POWEROFF, BASE + (off_auto - hooks)
    /* slot 2: start (V1HOOKS) */
    .short  2, 0
    .long   SITE_START, START, BASE + (start_hook - hooks)
    /* slots 3-15: free (erased flash) */
    .fill   13 * 16, 1, 0xFF
.Lname:     /* \\fls0\CUHOOKS.BIN in UTF-16 (19 units with the 0) */
    .short  0x5C, 0x5C, 0x66, 0x6C, 0x73, 0x30, 0x5C, 0x43, 0x55, 0x48
    .short  0x4F, 0x4F, 0x4B, 0x53, 0x2E, 0x42, 0x49, 0x4E, 0
    .align  2

/* the patched call sites jump here: jsr @rN with mov #1,r4 in the delay slot */
off_key:
    bra     off_common
    mov     #0, r0
off_auto:
    bra     off_common
    mov     #1, r0

/* frame (r15): CTX 0..31, PATH 32..71, HDR 72..343 */
#define F_CTX   0
#define F_PATH  32
#define F_HDR   72
#define HDR_LEN 272
#define FRAME   344

off_common:
    mov     r4, r1
    mov     #1, r2
    cmp/eq  r2, r1
    bt      1f
    mov.l   .Lpoweroff, r1          /* not PowerOff(1): the stock call, untouched */
    jmp     @r1
    nop
1:  mov.l   r8, @-r15
    mov.l   r9, @-r15
    mov.l   r10, @-r15
    mov.l   r11, @-r15
    mov.l   r12, @-r15
    mov.l   r13, @-r15
    mov.l   r14, @-r15
    sts.l   pr, @-r15
    mov     #-(FRAME / 4), r1
    shll2   r1
    add     r1, r15
    mov     r0, r9                  /* site flags */
    mov     #-1, r10                /* fd: none */
    mov     #0, r13                 /* 1 once the VRAM is kept */
    mov     #1, r12                 /* the action: 1 = the stock off */

    /* a cable (external power): the stock off, no file opened */
    mov.l   .Lport, r1
    mov.b   @r1, r0
    tst     #2, r0
    bf      .Lfail
    /* the file's name to the stack (BFile is not handed flash) */
    mov.l   .Lnameaddr, r1
    mov     r15, r2
    add     #F_PATH, r2
    mov     #19, r3
2:  mov.w   @r1+, r0
    mov.w   r0, @r2
    dt      r3
    bf.s    2b
    add     #2, r2
    mov     r15, r4
    add     #F_PATH, r4
    mov     #1, r5                  /* read only */
    mov.l   .Lopen, r0
    jsr     @r0
    nop
    cmp/pz  r0
    bf      .Lfail
    mov     r0, r10

    /* its header and entries */
    mov     r10, r4
    mov     r15, r5
    add     #F_HDR, r5
    mov     #(HDR_LEN / 4), r6
    shll2   r6
    mov     #0, r7
    mov.l   .Lread, r0
    jsr     @r0
    nop
    mov     r0, r8                  /* bytes read */
    mov     r15, r1
    add     #F_HDR, r1
    mov.l   @r1, r2
    mov.l   .Lmagic, r3
    cmp/eq  r3, r2
    bf      .Lfail
    mov.w   @(4,r1), r0
    cmp/eq  #1, r0
    bf      .Lfail
    mov.w   @(6,r1), r0
    extu.w  r0, r3                  /* n */
    tst     r3, r3
    bt      .Lfail
    mov     #8, r2
    cmp/hi  r2, r3
    bt      .Lfail
    mov     r3, r2                  /* 16 + 32 n bytes must have been read */
    shll2   r2
    shll2   r2
    shll    r2
    add     #16, r2
    cmp/gt  r8, r2
    bt      .Lfail
    mov     r1, r11
    add     #16, r11                /* the first entry */
3:  mov.w   @r11, r0
    extu.w  r0, r0
    cmp/eq  #1, r0                  /* id 1: power-off */
    bt      4f
    dt      r3
    bf.s    3b
    add     #32, r11
.Lfail:                             /* (near the checks above) */
    bra     .Lfinish
    nop

4:  /* the entry: link the VRAM's P1 address, 0 < size <= 0x28800, link <= entry
       < link + size, entry even */
    mov.l   @(12,r11), r1
    mov.l   .Lp1, r2
    cmp/eq  r2, r1
    bf      .Lfinish
    mov.l   @(8,r11), r3            /* size */
    tst     r3, r3
    bt      .Lfinish
    mov.l   .Lscratch, r4
    cmp/hi  r4, r3
    bt      .Lfinish
    mov.l   @(16,r11), r5           /* entry */
    cmp/hs  r2, r5
    bf      .Lfinish
    mov     r2, r6
    add     r3, r6
    cmp/hs  r6, r5
    bt      .Lfinish
    mov     r5, r0
    tst     #1, r0
    bf      .Lfinish

    /* the off message's scratch, as it takes it: the SPU's RAM on and cleared, a
       block of it, and the VRAM kept in that block, XRAM, YRAM and ILRAM */
    mov.l   .Lspuinit, r0
    jsr     @r0
    mov     #1, r4
    mov.l   .Lspualloc, r0
    mov.l   .Lblock, r4
    jsr     @r0
    nop
    tst     r0, r0
    bt      .Lfinish                /* (no block: the stock off) */
    mov.l   r0, @(F_CTX + 28, r15)  /* (kept here until the context is made) */
    bsr     vram_keep
    mov     #1, r4
    mov     #1, r13

    /* the payload into the VRAM's memory, the file closed */
    bsr     purge
    nop
    mov     r10, r4
    mov.l   .Lvram, r5
    mov.l   @(8,r11), r6
    mov.l   @(4,r11), r7
    mov.l   .Lread, r0
    jsr     @r0
    nop
    mov     r0, r8                  /* bytes read */
    mov     r10, r4
    mov.l   .Lclose, r0
    jsr     @r0
    nop
    mov     #-1, r10
    mov.l   @(8,r11), r3
    cmp/eq  r3, r8
    bf      .Lfinish
    /* from here to its end no interrupt: nothing of the OS's may write the
       VRAM's memory under the payload (r8: the SR to go back to) */
    stc     sr, r8
    mov     r8, r0
    or      #0xF0, r0
    ldc     r0, sr
    /* its checksum, read through P1 */
    mov.l   .Lp1, r1
    mov.l   .Lfnv0, r0
    mov.l   .Lfnvp, r2
5:  mov.b   @r1+, r4
    extu.b  r4, r4
    xor     r4, r0
    mul.l   r2, r0
    dt      r3
    bf.s    5b
    sts     macl, r0
    mov.l   @(20,r11), r1
    cmp/eq  r1, r0
    bt      15f
    ldc     r8, sr
    bra     .Lfinish
    nop
15: /* nothing old in the instruction cache */
    mov.l   .Lp1, r1
    mov.l   .Lscratch, r2
    add     r1, r2
6:  icbi    @r1
    add     #32, r1
    cmp/hs  r2, r1
    bf      6b
    synco

    /* the context, then the payload */
    mov     #32, r0
    mov.l   r0, @(F_CTX + 0, r15)
    mov.l   .Labi, r0               /* abi 1, id 1 */
    mov.l   r0, @(F_CTX + 4, r15)
    mov.l   r9, @(F_CTX + 8, r15)
    mov.l   .Lostag, r0
    mov.l   r0, @(F_CTX + 12, r15)
    mov     #1, r0
    mov.l   r0, @(F_CTX + 16, r15)
    mov.l   .Lp1, r1
    mov.l   r1, @(F_CTX + 20, r15)
    mov.l   .Lscratch, r2
    add     r1, r2
    mov.l   r2, @(F_CTX + 24, r15)
    mov.l   @(F_CTX + 28, r15), r14  /* (the SPU block, until now) */
    mov.l   @(8,r11), r0
    mov.l   r0, @(F_CTX + 28, r15)
    mov.l   @(16,r11), r0
    jsr     @r0
    mov     r15, r4
    ldc     r8, sr                  /* interrupts as they were */
    mov     r0, r12
    mov.l   r14, @(F_CTX + 28, r15)  /* (the SPU block again, for vram_keep) */

.Lfinish:
    mov     r10, r0
    cmp/pz  r0
    bf      7f
    mov     r10, r4
    mov.l   .Lclose, r0
    jsr     @r0
    nop
7:  tst     r13, r13
    bt      8f
    bsr     purge                   /* (the payload's writes, through P1) */
    nop
    bsr     vram_keep               /* the VRAM back, every byte */
    mov     #0, r4
8:  mov     #1, r4
    tst     r12, r12
    bf      9f
    /* PowerOff(0): the user's backlight level kept */
    mov.l   .Llvuser, r1
    mov.b   @r1, r0
    extu.b  r0, r0
    mov     r0, r2
    add     #-1, r2
    mov     #5, r3
    cmp/hs  r3, r2                  /* user - 1 &gt;= 5: not 1..5, left alone */
    bt      10f
    mov.l   .Llvapplied, r1
    mov.b   r0, @r1
10: mov     #0, r4
9:  mov     #(FRAME / 4), r1
    shll2   r1
    add     r1, r15
    lds.l   @r15+, pr
    mov.l   @r15+, r14
    mov.l   @r15+, r13
    mov.l   @r15+, r12
    mov.l   @r15+, r11
    mov.l   @r15+, r10
    mov.l   @r15+, r9
    mov.l   @r15+, r8
    mov.l   .Lpoweroff, r1
    jmp     @r1                     /* returns to the OS's caller */
    nop

/* vram_keep(r4: 1 keep, 0 put back): the VRAM's 0x28800 bytes and the four places,
   as the off message splits them. The SPU block is at @(F_CTX + 28) of the caller's
   frame: r15 + 4 here (bsr: no frame of its own) is not used: the caller's r15 is. */
vram_keep:
    mov.l   @(F_CTX + 28, r15), r1  /* the SPU block */
    mov.l   .Lvram, r2
    mov.l   .Lblock, r3
    sts     pr, r7
    bsr     move
    nop
    mov.l   .Lxram, r1
    mov.w   .Lx8k, r3
    bsr     move
    nop
    mov.l   .Lyram, r1
    mov.w   .Lx8k, r3
    bsr     move
    nop
    mov.l   .Lilram, r1
    mov.w   .Lx4k, r3
    bsr     move
    nop
    lds     r7, pr
    rts
    nop

/* move: r3 bytes (a multiple of 4) between the place r1 and the VRAM at r2 (r2
   advances); r4 = 1: VRAM to the place, 0: back. r0, r1, r3, r5 used. */
move:
    shlr2   r3
11: tst     r4, r4
    bt      12f
    mov.l   @r2, r0
    bra     13f
    mov.l   r0, @r1
12: mov.l   @r1, r0
    mov.l   r0, @r2
13: add     #4, r1
    dt      r3
    bf.s    11b
    add     #4, r2
    rts
    nop

/* purge: the operand cache's lines for the scratch's P1 addresses written back and
   dropped (so no line written through P1 lands on the VRAM later, and P1 reads see
   what was written through P2) */
purge:
    mov.l   .Lp1, r1
    mov.l   .Lscratch, r2
    add     r1, r2
14: ocbp    @r1
    add     #32, r1
    cmp/hs  r2, r1
    bf      14b
    synco
    rts
    nop

/* START (id 2): r4 the setjmp value. Frame (r15): PATH 0..39, HDR 40..311 */
#define S_PATH  0
#define S_HDR   40
#define S_FRAME 312
start_hook:
    mov.l   r8, @-r15
    mov.l   r9, @-r15
    mov.l   r10, @-r15
    mov.l   r11, @-r15
    sts.l   pr, @-r15
    mov     r4, r8                  /* the setjmp value: 0 = this start */
    mov.l   .Lstartflag, r1
    mov.b   @r1, r9                 /* (stored in the OS's delay slot just before) */
    mov.l   .Lstart, r0
    jsr     @r0                     /* the stock call, r4-r7 as the OS gave them */
    nop
    mov     r0, r10                 /* its r0, returned as it was */
    tst     r8, r8
    bf      .Ls_out                 /* a longjmp back: nothing */
    extu.b  r9, r9
    tst     r9, r9
    bf      .Ls_out                 /* the error recovery's call: nothing */
    mov.l   .Lport, r1              /* a cable: nothing, no file opened */
    mov.b   @r1, r0
    tst     #2, r0
    bf      .Ls_out
    mov.w   .Lsframe, r1
    sub     r1, r15
    mov.l   .Lnameaddr, r1          /* the file's name to the stack */
    mov     r15, r2
    mov     #19, r3
21: mov.w   @r1+, r0
    mov.w   r0, @r2
    dt      r3
    bf.s    21b
    add     #2, r2
    mov     r15, r4
    mov     #1, r5                  /* read only */
    mov.l   .Lopen, r0
    jsr     @r0
    nop
    cmp/pz  r0
    bf      .Ls_frame               /* no file: nothing */
    mov     r0, r11                 /* fd */
    mov     r11, r4
    mov     r15, r5
    add     #S_HDR, r5
    mov     #(HDR_LEN / 4), r6
    shll2   r6
    mov     #0, r7
    mov.l   .Lread, r0
    jsr     @r0
    nop
    mov     r0, r8                  /* bytes read */
    mov     r11, r4
    mov.l   .Lclose, r0
    jsr     @r0
    nop
    mov     r15, r1
    add     #S_HDR, r1
    mov.l   @r1, r2
    mov.l   .Lmagic, r3
    cmp/eq  r3, r2
    bf      .Ls_frame
    mov.w   @(4,r1), r0
    cmp/eq  #1, r0                  /* layout 1 */
    bf      .Ls_frame
    mov.w   @(6,r1), r0
    extu.w  r0, r3                  /* n, 1..8 */
    tst     r3, r3
    bt      .Ls_frame
    mov     #8, r2
    cmp/hi  r2, r3
    bt      .Ls_frame
    mov     r3, r2                  /* 16 + 32 n bytes must have been read */
    shll2   r2
    shll2   r2
    shll    r2
    add     #16, r2
    cmp/gt  r8, r2
    bt      .Ls_frame
    add     #16, r1                 /* the first entry */
22: mov.w   @r1, r0
    extu.w  r0, r0
    cmp/eq  #2, r0                  /* id 2: start */
    bt      23f
    dt      r3
    bf.s    22b
    add     #32, r1
    bra     .Ls_frame               /* no entry: nothing */
    nop
23: mov.w   .Lkpw, r4               /* the event, as GetKey posts one */
    mov.l   .Lpost, r0
    jsr     @r0
    mov     #0, r5
.Ls_frame:
    mov.w   .Lsframe, r1
    add     r1, r15
.Ls_out:
    mov     r10, r0
    lds.l   @r15+, pr
    mov.l   @r15+, r11
    mov.l   @r15+, r10
    mov.l   @r15+, r9
    rts
    mov.l   @r15+, r8

    .align 1
.Lsframe: .short S_FRAME
.Lkpw:    .short 0x75F7             /* the start event (blob.S runs the loader's power-on start) */
.Lx8k:    .short 0x2000
.Lx4k:    .short 0x1000
    .align 2
.Lpoweroff: .long POWEROFF
.Lopen:     .long OPEN
.Lclose:    .long CLOSE
.Lread:     .long READ
.Lspuinit:  .long SPUINIT
.Lspualloc: .long SPUALLOC
.Llvapplied: .long LV_APPLIED
.Llvuser:   .long LV_USER
.Lostag:    .long OS_TAG
.Lport:     .long 0xA4050162
.Lmagic:    .long 0x43554846        /* 'CUHF' */
.Lp1:       .long 0x8C000000
.Lvram:     .long 0xAC000000
.Lscratch:  .long 0x28800
.Lblock:    .long 0x23800
.Lxram:     .long 0xE5007000
.Lyram:     .long 0xE5017000
.Lilram:    .long 0xE5200000
.Lfnv0:     .long 0x811C9DC5
.Lfnvp:     .long 0x01000193
.Labi:      .long 0x00010001
.Lnameaddr: .long BASE + (.Lname - hooks)
.Lstart:    .long START
.Lstartflag: .long START_FLAG
.Lpost:     .long POST
