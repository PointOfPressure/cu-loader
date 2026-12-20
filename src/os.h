/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - what the shared code needs from the outside world.
 * On the calculator these are OS calls (through the MMU wrapper, src/calc/os_calc.c)
 * and register pokes (src/calc/hw_calc.c). On the host they are stand-ins (host/). */
#ifndef CU_OS_H
#define CU_OS_H

#include "types.h"

/* Key codes returned by GetKey */
#define KEY_EXIT     30002
#define KEY_MENU     30003
#define KEY_EXE      30004
#define KEY_VARS     30016
#define KEY_UP       30018
#define KEY_LEFT     30020
#define KEY_RIGHT    30021
#define KEY_DOWN     30023
#define KEY_SETTINGS 30037
#define KEY_TOOLS    30068
#define KEY_CATALOG  30100

typedef struct {
    u16 index;
    u16 type;          /* 0 = folder */
    u32 file_size;
    u32 data_size;
    u32 property;
    void *address;
} FileInfo;

/* OS functions */
void *malloc(unsigned long size);
void free(void *p);
void Bdisp_PutDisp_DD(void);
void Bdisp_AllClr_VRAM(void);
void *GetVRAMAddress(void);
void PrintMini(int *x, int *y, const char *s, int mode, int xlimit, int a, int b,
               int fg, int bg, int write, int measure);
void MMPrintRef(int *x, int *y, const char *s, int mode, int xlimit, int a, int b,
                int fg, int bg, int write, int measure);
void DrawFrameC3(int c);
int GetKey(int *key);
int BFile_Open(const u16 *path, int mode);
int BFile_Close(int fd);
int BFile_Size(int fd);
int BFile_Read(int fd, void *buf, int size, int pos);
int BFile_Block(int fd, int offset, void **ptr);
int BFile_FindFirst(const u16 *pattern, int *handle, u16 *found, FileInfo *info);
int BFile_FindNext(int handle, u16 *found, FileInfo *info);
int BFile_FindClose(int handle);
void BFile_NameToStr_ncpy(char *dst, const u16 *src, int n);
void OS_InnerWait_ms(int ms);
int Timer_Deinstall(int id);
int USB_PollRX(void);
int USB_ClearRX(void);
int USB_Open(short p);
int USB_ForceClose(int one);
int USB_Read(u8 *buf, int size, short *count);
int USB_Write(const u8 *buf, int count);
void BatteryIcon(int state);
int UpdateBatteryState(void);
void USBConnectPopup(void);

/* V1OSAPP: Casio's HOME (os_calc.c; OS 02.00 and 02.20 only) */
int home_known(void);                     /* HOME's poster, cursor and app table were proved */
int home_app_pos(const char *name);       /* HOME's position of the app named so ("@SSHEET"), or -1 */
int home_open(int pos);                   /* cursor to pos, EXE posted: HOME opens it. 0, or -1 */

/* Hardware (not OS calls) */
void mmu_on(void);
void mmu_off(void);
void tlb_invalidate(void);
void tlb_write(int entry, u32 pteh, u32 ptel);  /* set URC, PTEH, PTEL, ldtlb */
void tlb_done(void);                            /* URC back to 0 */
void cache_writeback(u32 addr, u32 len);        /* ocbwb on every 32-byte line */
void cache_invalidate_all(void);                /* CCR |= ICI | OCI */
int addin_call(u32 entry, u32 *info);           /* r4 = 'MPM0', r5 = info */
int key_ac_down(void);
const u8 *exam_log(void);                       /* the OS's Exam Mode log (exam.c) */

#endif
