/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - host stand-ins for the OS calls and hardware (tests only). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "loader.h"
#include "os.h"
#include "host.h"

u16 host_vram[216 * 384];
static u8 *osimg;

int host_init(const char *path)
{
    FILE *f = fopen(path, "rb");
    long n;
    if (!f)
        return -1;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    osimg = malloc(n);
    if (fread(osimg, 1, n, f) != (size_t)n)
        return -1;
    fclose(f);
    return 0;
}

/* ---- screen ---- */

void *GetVRAMAddress(void) { return host_vram; }
void Bdisp_PutDisp_DD(void) {}
void DrawFrameC3(int c) { (void)c; }

void Bdisp_AllClr_VRAM(void)
{
    int i;
    for (i = 0; i < 216 * 384; i++)
        host_vram[i] = 0xFFFF;
}

static void put(int x, int y, int c)
{
    if (x >= 0 && x < 384 && y >= 0 && y < 216)
        host_vram[y * 384 + x] = (u16)c;
}

static unsigned be16(u32 off) { return osimg[off] << 8 | osimg[off + 1]; }

static void font_print(u32 data, u32 index, int rows, int missing, int *x, int *y,
                       const char *s, int fg, int measure)
{
    for (; *s; s++) {
        u32 e = index + 4 * (u8)*s;
        unsigned off = be16(e), w = be16(e + 2);
        int r, c, bpr;
        if (w == 0) {
            *x += missing;
            continue;
        }
        bpr = w <= 8 ? 1 : 2;
        if (!measure) {
            for (r = 0; r < rows; r++) {
                const u8 *p = osimg + data + off + r * bpr;
                unsigned bits = bpr == 1 ? (unsigned)p[0] << 8 : (unsigned)(p[0] << 8 | p[1]);
                for (c = 0; c < (int)w; c++)
                    if (bits & (0x8000u >> c))
                        put(*x + c, *y + r, fg);
            }
        }
        *x += w;
    }
}

void PrintMini(int *x, int *y, const char *s, int mode, int xl, int a, int b, int fg,
               int bg, int wr, int me)
{
    (void)mode; (void)xl; (void)a; (void)b; (void)bg; (void)wr;
    font_print(0x4B4E1C, 0x4B6040, 18, 12, x, y, s, fg, me);
}

void MMPrintRef(int *x, int *y, const char *s, int mode, int xl, int a, int b, int fg,
                int bg, int wr, int me)
{
    (void)mode; (void)xl; (void)a; (void)b; (void)bg; (void)wr;
    font_print(0x4BD75C, 0x4BDE7C, 16, 9, x, y, s, fg, me);
}

int UpdateBatteryState(void) { return 3; }

static void hline(int y, int x0, int x1)
{
    for (; x0 <= x1; x0++)
        put(x0, y, 0xFFFF);
}

void BatteryIcon(int st)
{
    int y;
    (void)st;
    hline(1, 5, 11);
    put(5, 2, 0xFFFF); put(11, 2, 0xFFFF);
    hline(3, 2, 5); hline(3, 11, 14);
    for (y = 4; y <= 18; y++) { put(2, y, 0xFFFF); put(14, y, 0xFFFF); }
    hline(19, 2, 14);
    for (y = 4; y <= 5; y++) hline(y, 7, 9);
    for (y = 6; y <= 16; y++) hline(y, 5, 11);
}

int GetKey(int *key) { *key = KEY_EXIT; return 1; }
void OS_InnerWait_ms(int ms) { (void)ms; }
int Timer_Deinstall(int id) { (void)id; return 0; }
void USBConnectPopup(void) {}
int USB_PollRX(void) { return 0; }
int USB_ClearRX(void) { return 0; }
int USB_Open(short p) { (void)p; return 0; }
int USB_ForceClose(int one) { (void)one; return 0; }
int USB_Read(u8 *b, int n, short *c) { (void)b; (void)n; *c = 0; return 0; }
int USB_Write(const u8 *b, int n) { (void)b; (void)n; return 0; }
int key_ac_down(void) { return 1; }

/* The OS's Exam Mode log (exam.c): erased unless a test writes records into it */
u8 host_exam_log[EXAM_SLOTS * EXAM_SLOT];
static int exam_log_ready;
const u8 *exam_log(void)
{
    if (!exam_log_ready)
        host_exam_reset();
    return host_exam_log;
}
void host_exam_reset(void)
{
    memset(host_exam_log, 0xFF, sizeof(host_exam_log));
    exam_log_ready = 1;
}
void host_exam_record(int slot, u16 marker, u16 state)
{
    u8 *s;
    if (!exam_log_ready)
        host_exam_reset();
    s = host_exam_log + slot * EXAM_SLOT;
    s[0] = (u8)(marker >> 8); s[1] = (u8)marker;
    s[2] = (u8)(state >> 8);  s[3] = (u8)state;
    s[4] = 0; s[5] = 1;                       /* kind 1 */
}

/* ---- fake storage ---- */

struct ffile {
    char name[64];
    u8 *data;          /* NULL for fakes without content */
    int size, block_err, open_err;
};
static struct ffile files[300];
static int nfiles, find_err, find_pos, last_read = -1;
static int open_fd[16];

int host_os_calls_with_mmu;
int host_mmu_on;
#define OSCALL() do { if (host_mmu_on) host_os_calls_with_mmu++; } while (0)

void fs_reset(void) { nfiles = 0; find_err = 0; last_read = -1; }
void fs_set_find_err(int rc) { find_err = rc; }
int fs_last_read_file(void) { return last_read; }

void fs_add(const char *name, const char *hostfile)
{
    struct ffile *f = &files[nfiles++];
    FILE *fp = fopen(hostfile, "rb");
    memset(f, 0, sizeof(*f));
    strcpy(f->name, name);
    if (!fp) {
        fprintf(stderr, "missing %s\n", hostfile);
        exit(2);
    }
    fseek(fp, 0, SEEK_END);
    f->size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    f->data = malloc(f->size);
    if (fread(f->data, 1, f->size, fp) != (size_t)f->size)
        exit(2);
    fclose(fp);
}

/* FLASH1: a file with content but no host file (a big add-in for flash mode) */
void fs_add_mem(const char *name, int size)
{
    struct ffile *f = &files[nfiles++];
    int i;
    memset(f, 0, sizeof(*f));
    strcpy(f->name, name);
    f->size = size;
    f->data = malloc(size);
    for (i = 0; i < size; i++)
        f->data[i] = (u8)(i ^ (i >> 12));
}

/* V1HOOKS: a small file with the given bytes (CUSTART.BIN) */
void fs_add_data(const char *name, const void *data, int size)
{
    struct ffile *f = &files[nfiles++];
    memset(f, 0, sizeof(*f));
    strcpy(f->name, name);
    f->size = size;
    f->data = malloc(size ? size : 1);
    memcpy(f->data, data, size);
}

void fs_add_fake(const char *name, int size, int block_err, int open_err)
{
    struct ffile *f = &files[nfiles++];
    memset(f, 0, sizeof(*f));
    strcpy(f->name, name);
    f->size = size;
    f->block_err = block_err;
    f->open_err = open_err;
}

static void fill_found(int i, u16 *found, FileInfo *info)
{
    int k;
    for (k = 0; files[i].name[k]; k++)
        found[k] = (u8)files[i].name[k];
    found[k] = 0;
    memset(info, 0, sizeof(*info));
    info->index = (u16)i;
    info->type = 1;
    info->file_size = files[i].size;
    info->data_size = files[i].size;
}

int BFile_FindFirst(const u16 *pat, int *h, u16 *found, FileInfo *info)
{
    const char *want = "\\\\fls0\\*.g3a";
    int k;
    OSCALL();
    for (k = 0; want[k]; k++)
        if (pat[k] != (u8)want[k])
            return -3;
    if (pat[k])
        return -3;
    if (find_err)
        return find_err;
    *h = 0;
    find_pos = 0;
    if (nfiles == 0)
        return -1;
    fill_found(0, found, info);
    return 0;
}

int BFile_FindNext(int h, u16 *found, FileInfo *info)
{
    OSCALL();
    if (h != 0)
        return -3;
    if (++find_pos >= nfiles)
        return -16;
    fill_found(find_pos, found, info);
    return 0;
}

int BFile_FindClose(int h) { OSCALL(); (void)h; return 0; }

void BFile_NameToStr_ncpy(char *d, const u16 *s, int n)
{
    int i;
    OSCALL();
    for (i = 0; i < n && s[i]; i++)
        d[i] = (char)s[i];
    for (; i < n; i++)
        d[i] = (char)0xFF;      /* like the OS: 0xFF fill, no terminator */
}

int BFile_Open(const u16 *path, int mode)
{
    const char *pre = "\\\\fls0\\";
    int i, k, fd;
    OSCALL();
    if (mode != 1)
        return -2;
    for (k = 0; pre[k]; k++)
        if (path[k] != (u8)pre[k])
            return -1;
    for (i = 0; i < nfiles; i++) {
        int j;
        for (j = 0; files[i].name[j] && path[k + j] == (u8)files[i].name[j]; j++)
            ;
        if (!files[i].name[j] && !path[k + j])
            break;
    }
    if (i == nfiles)
        return -1;
    if (files[i].open_err)
        return files[i].open_err;
    for (fd = 0; fd < 16 && open_fd[fd]; fd++)
        ;
    if (fd == 16)
        return -24;
    open_fd[fd] = i + 1;
    return fd;
}

static struct ffile *fd_file(int fd)
{
    if (fd < 0 || fd >= 16 || !open_fd[fd]) {
        fprintf(stderr, "bad fd %d\n", fd);
        exit(3);
    }
    return &files[open_fd[fd] - 1];
}

int BFile_Close(int fd) { OSCALL(); fd_file(fd); open_fd[fd] = 0; return 0; }
int BFile_Size(int fd) { OSCALL(); return fd_file(fd)->size; }

u32 host_block_ptr[0x5000];   /* FLASH1: every pointer BFile_Block gave, masked as PTEL */
int host_nblock;

/* Separate allocations per 4 KiB block, sized to the end of the block, so reading
 * across a block boundary is caught by the address sanitizer. Never freed: the OS
 * pointers stay valid after close too. */
int BFile_Block(int fd, int off, void **ptr)
{
    struct ffile *f = fd_file(fd);
    int end = (off | 0xFFF) + 1;
    u8 *p;
    OSCALL();
    if (f->block_err)
        return f->block_err;
    if (off < 0 || off >= f->size || !f->data)
        return -5;
    if (end > f->size)
        end = f->size;
    p = malloc(end - off);
    memcpy(p, f->data + off, end - off);
    *ptr = p;
    last_read = open_fd[fd] - 1;                         /* FLASH1: flash mode reads no code */
    if (host_nblock < (int)(sizeof(host_block_ptr) / sizeof(host_block_ptr[0])))
        host_block_ptr[host_nblock++] = (u32)(uptr)p & 0x1FFFFFFF;
    return 0;
}

u32 host_read_addr, host_read_size;
static int read_ret_once;
void fs_set_read_ret(int rc) { read_ret_once = rc; }

int BFile_Read(int fd, void *buf, int size, int pos)
{
    struct ffile *f = fd_file(fd);
    uptr a = (uptr)buf;
    int n;
    OSCALL();
    host_read_addr = (u32)a;
    host_read_size = size;
    if (read_ret_once) {
        n = read_ret_once;
        read_ret_once = 0;
        return n;
    }
    if (pos < 0 || pos > f->size)
        return -11;
    n = f->size - pos < size ? f->size - pos : size;
    last_read = open_fd[fd] - 1;
    if (a >= 0x8C000000u && a < 0x8D000000u) {
        /* calculator RAM: only check where it goes */
        if (a + size > 0x8C7F0000u) {
            fprintf(stderr, "read into the loader\n");
            exit(3);
        }
        return n;
    }
    memcpy(buf, f->data + pos, n);
    return n;
}

/* ---- hardware ---- */

struct tlb_rec host_tlb[64];
int host_tlb_invalidated, host_ccr_reset;
int (*host_addin)(u32 entry, u32 sig, u32 *info);

void mmu_on(void) { host_mmu_on = 1; }
void mmu_off(void) { host_mmu_on = 0; }
void tlb_invalidate(void) { memset(host_tlb, 0, sizeof(host_tlb)); host_tlb_invalidated = 1; }
int host_bad_order;
void tlb_write(int e, u32 pteh, u32 ptel)
{
    if (!host_mmu_on || !host_tlb_invalidated)
        host_bad_order++;          /* TI first, then MMU on, then the entries */
    host_tlb[e].set = 1;
    host_tlb[e].pteh = pteh;
    host_tlb[e].ptel = ptel;
}
void tlb_done(void) {}
u32 host_wb[8][2];
int host_nwb;
void cache_writeback(u32 addr, u32 len)
{
    if (host_nwb < 8) {
        host_wb[host_nwb][0] = addr & ~31u;
        host_wb[host_nwb++][1] = addr + len;
    }
}
void cache_invalidate_all(void) { host_ccr_reset = 1; }

int addin_call(u32 entry, u32 *info)
{
    return host_addin ? host_addin(entry, 0x4D504D30, info) : 0;
}

int write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    int i;
    if (!f)
        return -1;
    fprintf(f, "P6\n384 216\n255\n");
    for (i = 0; i < 216 * 384; i++) {
        u16 v = host_vram[i];
        fputc((v >> 11) << 3, f);
        fputc(((v >> 5) & 63) << 2, f);
        fputc((v & 31) << 3, f);
    }
    fclose(f);
    return 0;
}

/* The fakes keep their buffers on purpose (OS block pointers outlive close). */
const char *__asan_default_options(void) { return "detect_leaks=0"; }

/* FLASH1: flash mode's exception table and VBR (vbr.S on the calculator) */
char cu_vbr[1];
u32 cu_os_vbr, cu_ftable, cu_fpages, cu_furc;
static u32 host_ftable[FTABLE_MAX];
u32 *const cu_ftable_mem = host_ftable;
static u32 host_vbr;
u32 cu_get_vbr(void) { return host_vbr; }
/* FLASH3: cu_fscall's address is only passed on (tag 0x14); cu_tlb_drop counts its calls */
char cu_fscall[1];
int host_tlb_drops;
void cu_tlb_drop(u32 pages) { (void)pages; host_tlb_drops++; }
void cu_set_vbr(u32 vbr) { host_vbr = vbr; }

/* V1OSAPP: Casio's HOME (US order, as the emulator's: a stand-in list) */
int host_home_known = 1;
const char *host_home_names[24] = {
    "@CALC", "@STAT", "@DIST", "@SSHEET", "@GRAPH", "@DYNA", "@CONICS", "@3DGRAPH", "@RECUR",
    "@EQUA", "@INEQU", "@PYTHON", "@BASEN", "@FINANCE", "@GEOM", "@DBASE", "@PROBSIM", "@E-CON5",
    "@MEMORY", "@SYSTEM", "@EXAM", 0
};
int host_home_opened, host_home_pos = -1;
u8 host_return[32];
u8 *const cu_return_mem = host_return;

int home_known(void) { return host_home_known; }

int home_app_pos(const char *name)
{
    int i;
    if (!host_home_known)
        return -1;
    for (i = 0; i < 23 && host_home_names[i]; i++)
        if (!strcmp(host_home_names[i], name))
            return i;
    return -1;
}

int home_open(int pos)
{
    if (!host_home_known || pos < 0 || pos > 22)
        return -1;
    if (host_mmu_on)
        host_os_calls_with_mmu++;
    host_home_opened++;
    host_home_pos = pos;
    return 0;
}
