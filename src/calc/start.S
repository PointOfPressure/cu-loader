/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - entry, self-relocation, OS call wrapper, add-in call. */

    .section .text.start, "ax"
    .global _start

/* The hook blob reads mpm.bin to 0x8C700000 and calls its first byte. Copy the
 * whole image (a multiple of 32 bytes) to the link address 0x8C7F0000, write back
 * and invalidate each destination cache line, then jump there. This part uses only
 * PC-relative loads (mova, mov.l @(disp,pc)) so it runs from any address. */
_start:
    mova    .Lpool, r0          /* r0 = current address of .Lpool */
    mov     r4, r6              /* V1HOOKS: the blob's r4 (POWERON_MAGIC or not), kept for loader_main */
    mov.l   .Lpool_off, r1      /* .Lpool - _start */
    sub     r1, r0              /* r0 = current address of _start (source) */
    mov.l   .Ldst, r2           /* link address of _start */
    mov.l   .Lsize, r3          /* bytes to copy */
1:  mov     r2, r4              /* start of this line */
    mov     #8, r5              /* 8 longwords per 32-byte line */
2:  mov.l   @r0+, r1
    mov.l   r1, @r2
    dt      r5
    bf/s    2b
    add     #4, r2
    ocbwb   @r4
    icbi    @r4
    add     #-32, r3
    cmp/pl  r3
    bt      1b
    synco
    mov.l   .Lrelocated, r0
    jmp     @r0
    nop
    .align 2
.Lpool:
.Lpool_off:  .long .Lpool - _start
.Ldst:       .long _start
.Lsize:      .long _image_size
.Lrelocated: .long _relocated

    .text

/* Now running at the link address: clear bss, run the C code, return to the blob. */
_relocated:
    sts.l   pr, @-r15
    mov.l   .Lbss, r1
    mov.l   .Lbss_end, r2
    mov     #0, r0
3:  cmp/hs  r2, r1
    bt      4f
    mov.l   r0, @r1
    bra     3b
    add     #4, r1
4:  mov.l   .Lmain, r0
    jsr     @r0
    mov     r6, r4              /* loader_main(the blob's r4) */
    lds.l   @r15+, pr
    rts
    nop
    .align 2
.Lbss:      .long _bss_start
.Lbss_end:  .long _bss_end
.Lmain:     .long _loader_main

/* os_wrap: call the OS function whose address is in os_target with the caller's
 * r4-r7 and stack arguments untouched. If the MMU is on, turn it off around the
 * call (the OS crashes with it on). Not reentrant; the OS never calls back. */
    .global _os_wrap
_os_wrap:
    sts     pr, r0
    mov.l   .Lsaved_pr, r1
    mov.l   r0, @r1
    mov.l   .Lmmucr, r1
    mov.l   @r1, r0
    and     #1, r0              /* AT bit: is the MMU on? */
    mov.l   .Lsaved_at, r2
    mov.l   r0, @r2
    tst     r0, r0
    bt      5f
    mov.l   .Lmmu_off, r0
    mov.l   r0, @r1
    mov.l   .Lp2, r2
    icbi    @r2                 /* barrier */
5:  mov.l   .Los_target, r1
    mov.l   @r1, r1
    jsr     @r1
    nop
    mov.l   .Lsaved_at, r2
    mov.l   @r2, r2
    tst     r2, r2
    bt      6f
    mov.l   .Lmmucr, r1
    mov.l   .Lmmu_on, r2
    mov.l   r2, @r1
    mov.l   .Lp2, r2
    icbi    @r2                 /* barrier */
6:  mov.l   .Lsaved_pr, r1
    mov.l   @r1, r1
    lds     r1, pr
    rts
    nop
    .align 2
.Lsaved_pr: .long saved_pr
.Lsaved_at: .long saved_at
.Lmmucr:    .long 0xFF000010
.Lmmu_off:  .long (63 << 18) | (1 << 8)
.Lmmu_on:   .long (54 << 18) | (1 << 8) | 1
.Lp2:       .long 0xA0000000
.Los_target: .long _os_target

/* int addin_call(u32 entry, u32 *info): call entry(sig, info) with the MMU on.
 * The signature 0x4D504D30 ('MPM0') is the add-in ABI: existing add-ins check
 * for this value, so the old name stays here on purpose. */
    .global _addin_call
_addin_call:
    mov.l   r8, @-r15
    mov.l   r9, @-r15
    mov.l   r10, @-r15
    mov.l   r11, @-r15
    mov.l   r12, @-r15
    mov.l   r13, @-r15
    mov.l   r14, @-r15
    sts.l   pr, @-r15
    mov     r4, r1
    mov.l   .Lsig, r4           /* r4 = 'MPM0', r5 = info */
    jsr     @r1
    nop
    lds.l   @r15+, pr
    mov.l   @r15+, r14
    mov.l   @r15+, r13
    mov.l   @r15+, r12
    mov.l   @r15+, r11
    mov.l   @r15+, r10
    mov.l   @r15+, r9
    rts
    mov.l   @r15+, r8
    .align 2
.Lsig:      .long 0x4D504D30

    .section .bss
    .align 2
saved_pr:   .long 0
saved_at:   .long 0
