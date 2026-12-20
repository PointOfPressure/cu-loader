/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - link at 0x8C7F0000, 64 KiB for code, data and bss. */
OUTPUT_ARCH(sh4)
ENTRY(_start)

MEMORY { ram (rwx) : ORIGIN = 0x8C7F0000, LENGTH = 64K }

SECTIONS
{
    .text : {
        *(.text.start)
        *(.text .text.*)
    } > ram
    .rodata : { *(.rodata .rodata.*) } > ram
    .data : {
        *(.data .data.*)
        . = ALIGN(32);
    } > ram
    _image_size = . - ORIGIN(ram);
    .bss (NOLOAD) : {
        _bss_start = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        _bss_end = .;
    } > ram
    /DISCARD/ : { *(.comment) *(.eh_frame) }
    /* V1OSAPP: the return record lives in the last 32 bytes (osapp.c, RETURN_REC) */
    ASSERT(_bss_end <= 0x8C7FFFE0, "the loader's bss reaches the return record")
}
