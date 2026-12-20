/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - host stand-ins for the OS (tests only). */
#ifndef CU_HOST_H
#define CU_HOST_H

#include "types.h"

extern u16 host_vram[216 * 384];

/* fonts come from the stock 02.20 image */
int host_init(const char *os_image);

/* fake storage */
void fs_reset(void);
void fs_add(const char *name, const char *hostfile);              /* real g3a */
void fs_add_fake(const char *name, int size, int block_err, int open_err);
void fs_add_mem(const char *name, int size);   /* FLASH1: content, no host file */
void fs_add_data(const char *name, const void *data, int size);   /* V1HOOKS: these bytes */
extern u32 host_block_ptr[];                   /* FLASH1: BFile_Block's pointers, in order */
extern int host_nblock;
void fs_set_find_err(int rc);                                     /* FindFirst result */
int fs_last_read_file(void);                                      /* index or -1 */
void fs_set_read_ret(int rc);                 /* next BFile_Read returns rc */
extern u32 host_read_addr, host_read_size;

/* recorded hardware state */
struct tlb_rec { int set; u32 pteh, ptel; };
extern struct tlb_rec host_tlb[64];
extern int host_mmu_on, host_tlb_invalidated, host_os_calls_with_mmu;
extern int host_ccr_reset, host_bad_order;
extern u32 host_wb[8][2];   /* write-back ranges since the last reset */
extern int host_nwb;

/* fake add-in entry: called with the recorded state; returns the exit code */
extern int (*host_addin)(u32 entry, u32 sig, u32 *info);

int write_ppm(const char *path);

/* V1OSAPP: Casio's HOME as the hand-over sees it (os.h home_*) */
extern int host_home_known;              /* HOME proved: tag 0x21 given */
extern const char *host_home_names[24];  /* HOME's order; 0 ends it */
extern int host_home_opened, host_home_pos;   /* home_open calls, its last position */
extern u8 host_return[32];               /* the return record (cu_return_mem) */

/* the OS's Exam Mode log (exam.c): reset = all erased; record = write one slot */
extern u8 host_exam_log[];
void host_exam_reset(void);
void host_exam_record(int slot, u16 marker, u16 state);

#endif
