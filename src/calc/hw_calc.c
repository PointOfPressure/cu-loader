/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - MMU, TLB, cache and key register access (calculator). */
#include "../loader.h"
#include "../os.h"
#include "../loader.h"

u32 *const cu_ftable_mem = (u32 *)(uptr)FTABLE;   /* FLASH1 */
u8 *const cu_return_mem = (u8 *)(uptr)RETURN_REC;  /* V1OSAPP: P2, uncached */

#define MMUCR (*(volatile u32 *)0xFF000010)
#define PTEH  (*(volatile u32 *)0xFF000000)
#define PTEL  (*(volatile u32 *)0xFF000004)
#define CCR   (*(volatile u32 *)0xFF00001C)
#define KEY0  (*(volatile u16 *)0xA44B0000)

/* P2 (uncached, never translated): readable with the MMU on or off */
const u8 *exam_log(void)
{
    return (const u8 *)EXAM_LOG;
}

#define MMU_ON   ((54u << 18) | (1u << 8) | 1u)   /* URB 54, SV, AT */
#define MMU_OFF  ((63u << 18) | (1u << 8))        /* URB 63, SV */
#define URC_MASK (0x3Fu << 10)

static void barrier(void)
{
    __asm__ volatile("icbi @%0" : : "r"(0xA0000000) : "memory");
}

void mmu_on(void)
{
    MMUCR = MMU_ON;
    barrier();
}

void mmu_off(void)
{
    MMUCR = MMU_OFF;
    barrier();
}

void tlb_invalidate(void)
{
    MMUCR = MMUCR | 4u;                          /* TI */
    barrier();
}

void tlb_write(int entry, u32 pteh, u32 ptel)
{
    MMUCR = (MMUCR & ~URC_MASK) | ((u32)entry << 10);
    barrier();
    PTEH = pteh;
    PTEL = ptel;
    __asm__ volatile("ldtlb\n\tnop" : : : "memory");
}

void tlb_done(void)
{
    MMUCR = MMUCR & ~URC_MASK;
    barrier();
}

void cache_writeback(u32 addr, u32 len)
{
    u32 a, end = addr + len;
    for (a = addr & ~31u; a < end; a += 32)
        __asm__ volatile("ocbwb @%0" : : "r"(a) : "memory");
}

void cache_invalidate_all(void)
{
    CCR = CCR | (1u << 11) | (1u << 3);          /* ICI | OCI */
    barrier();
}

int key_ac_down(void)
{
    return KEY0 & 1;
}
