/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - OS function table, MMU-safe OS call stubs, main. */
#include "../loader.h"
#include "../os.h"
#include "../util.h"

enum {
    F_MALLOC, F_FREE, F_PUTDISP, F_ALLCLR, F_VRAM, F_PRINTMINI, F_MMPRINT, F_FRAME,
    F_GETKEY, F_OPEN, F_CLOSE, F_SIZE, F_READ, F_BLOCK, F_FINDFIRST, F_FINDNEXT,
    F_FINDCLOSE, F_NAMETOSTR, F_WAIT, F_TIMERDEL, F_USBPOLL, F_USBCLEAR, F_USBOPEN,
    F_USBCLOSE, F_USBREAD, F_USBWRITE, F_BATTICON, F_BATTSTATE, F_USBPOPUP,
    F_APPINDEX, F_POSTKEY, NF
};

static const char versions[4][11] = {
    "01.00.0000", "02.00.0000", "02.10.0000", "02.20.0000"
};

static const u32 tables[4][NF] = {
    { 0x8025E0FC, 0x8025DEC8, 0x80049184, 0x80049560, 0x8004579A, 0x80047288,
      0x80118980, 0x80049F1C, 0x8012EA7A, 0x8023FB90, 0x8023FD0E, 0x8023FDC4,
      0x80240082, 0x8023FFB2, 0x80240888, 0x80240B06, 0x80240C10, 0x80241B66,
      0x80216F4C, 0x800B13D4, 0x80258CEE, 0x80258D16, 0x801825B0, 0x80259082,
      0x80258CC2, 0x80258C82, 0x8023E31C, 0x8017CAC0, 0x800ABA08, 0, 0 },
    { 0x80366708, 0x803664D4, 0x8007A2D4, 0x8007A6B0, 0x8007569E, 0x8007718C,
      0x8018C220, 0x8007B06C, 0x801D2BBA, 0x803338D0, 0x80333A4E, 0x80333B04,
      0x80333DC2, 0x80333CF2, 0x803345C8, 0x80334846, 0x80334950, 0x803358A6,
      0x8030A2DC, 0x8010DEF0, 0x8034DA3E, 0x8034DA66, 0x8023EDAC, 0x8034DDD2,
      0x8034DA12, 0x8034D9D2, 0x8033207C, 0x80238F68, 0x800E7988, 0x8C0AFE28, 0x801D2AFE },
    { 0x803C9CCC, 0x803C9A98, 0x8007AF9A, 0x8007B454, 0x80076262, 0x80077D50,
      0x801E4AE4, 0x8007BF9C, 0x8022B47E, 0x80396338, 0x803964B6, 0x8039656C,
      0x8039682A, 0x8039675A, 0x80397030, 0x803972AE, 0x803973B8, 0x8039830E,
      0x8036CCF8, 0x8010F460, 0x803B07C6, 0x803B07EE, 0x802A0860, 0x803B0B5A,
      0x803B079A, 0x803B075A, 0x80394AE4, 0x8029AA1C, 0x800E8958, 0x8C0B1308, 0 },
    { 0x803CBFB0, 0x803CBD7C, 0x8007B4DE, 0x8007B998, 0x80076552, 0x80078040,
      0x801E6D08, 0x8007C4E0, 0x8022D6A2, 0x803985FC, 0x8039877A, 0x80398830,
      0x80398AEE, 0x80398A1E, 0x803992F4, 0x80399572, 0x8039967C, 0x8039A5D2,
      0x8036EFBC, 0x801101C8, 0x803B2AAA, 0x803B2AD2, 0x802A2A70, 0x803B2E3E,
      0x803B2A7E, 0x803B2A3E, 0x80396DA8, 0x8029CC2C, 0x800E9310, 0x8C0B1308, 0x8022D5E6 },
};

/* Versions whose OS function table is proved (NOTES.md). On any other version the
 * loader does not run at all. */
static const u8 supported[4] = { 0, 1, 0, 1 };

static const u32 *os;
void *os_target;              /* read by os_wrap (start.S) */
extern char os_wrap[];

/* Every OS call goes through os_wrap, which turns the MMU off around it. */
#define OS(i, ret, args) (os_target = (void *)os[i], (ret(*) args)(void *)os_wrap)

void *malloc(unsigned long n) { return OS(F_MALLOC, void *, (unsigned long))(n); }
void free(void *p) { OS(F_FREE, void, (void *))(p); }
void Bdisp_PutDisp_DD(void) { OS(F_PUTDISP, void, (void))(); }
void Bdisp_AllClr_VRAM(void) { OS(F_ALLCLR, void, (void))(); }
void *GetVRAMAddress(void) { return OS(F_VRAM, void *, (void))(); }
void PrintMini(int *x, int *y, const char *s, int mode, int xl, int a, int b, int fg,
               int bg, int wr, int me)
{
    OS(F_PRINTMINI, void, (int *, int *, const char *, int, int, int, int, int, int,
                           int, int))(x, y, s, mode, xl, a, b, fg, bg, wr, me);
}
void MMPrintRef(int *x, int *y, const char *s, int mode, int xl, int a, int b, int fg,
                int bg, int wr, int me)
{
    OS(F_MMPRINT, void, (int *, int *, const char *, int, int, int, int, int, int,
                         int, int))(x, y, s, mode, xl, a, b, fg, bg, wr, me);
}
void DrawFrameC3(int c) { OS(F_FRAME, void, (int))(c); }
int GetKey(int *k) { return OS(F_GETKEY, int, (int *))(k); }
int BFile_Open(const u16 *p, int m) { return OS(F_OPEN, int, (const u16 *, int))(p, m); }
int BFile_Close(int fd) { return OS(F_CLOSE, int, (int))(fd); }
int BFile_Size(int fd) { return OS(F_SIZE, int, (int))(fd); }
int BFile_Read(int fd, void *b, int n, int pos)
{
    return OS(F_READ, int, (int, void *, int, int))(fd, b, n, pos);
}
int BFile_Block(int fd, int off, void **p)
{
    return OS(F_BLOCK, int, (int, int, void **))(fd, off, p);
}
int BFile_FindFirst(const u16 *pat, int *h, u16 *found, FileInfo *fi)
{
    return OS(F_FINDFIRST, int, (const u16 *, int *, u16 *, FileInfo *))(pat, h, found, fi);
}
int BFile_FindNext(int h, u16 *found, FileInfo *fi)
{
    return OS(F_FINDNEXT, int, (int, u16 *, FileInfo *))(h, found, fi);
}
int BFile_FindClose(int h) { return OS(F_FINDCLOSE, int, (int))(h); }
void BFile_NameToStr_ncpy(char *d, const u16 *s, int n)
{
    OS(F_NAMETOSTR, void, (char *, const u16 *, int))(d, s, n);
}
void OS_InnerWait_ms(int ms) { OS(F_WAIT, void, (int))(ms); }
int Timer_Deinstall(int id) { return OS(F_TIMERDEL, int, (int))(id); }
int USB_PollRX(void) { return OS(F_USBPOLL, int, (void))(); }
int USB_ClearRX(void) { return OS(F_USBCLEAR, int, (void))(); }
int USB_Open(short p) { return OS(F_USBOPEN, int, (short))(p); }
int USB_ForceClose(int one) { return OS(F_USBCLOSE, int, (int))(one); }
int USB_Read(u8 *b, int n, short *c) { return OS(F_USBREAD, int, (u8 *, int, short *))(b, n, c); }
int USB_Write(const u8 *b, int n) { return OS(F_USBWRITE, int, (const u8 *, int))(b, n); }
void BatteryIcon(int st) { OS(F_BATTICON, void, (int))(st); }
int UpdateBatteryState(void) { return OS(F_BATTSTATE, int, (void))(); }
void USBConnectPopup(void) { OS(F_USBPOPUP, void, (void))(); }

/* GCC may emit calls to these two for struct copies; no C library is linked. */
void *memset(void *d, int c, unsigned long n) { mem_set(d, c, n); return d; }
void *memcpy(void *d, const void *s, unsigned long n) { mem_copy(d, s, n); return d; }

/* V1OSAPP: Casio's HOME, per version (NOTES.md "Hand-over to Casio's apps"): the cursor
 * (u16, the position HOME's EXE starts), the app table (32-byte entries in HOME's order:
 * name, main, ...; a 0 name after the last), and two literal words in HOME's own code
 * that must hold them (its start, which copies the cursor and builds the table), proved
 * with the key poster's bytes before tag 0x21 is given to an add-in. */
struct home_os { u32 cursor, table, lit_cursor, lit_table; };
static const struct home_os homes[4] = {
    { 0, 0, 0, 0 },
    { 0x8C0AFE2C, 0x8C0AFE4C, 0x8033F598, 0x8033F5A0 },
    { 0, 0, 0, 0 },
    { 0x8C0B130C, 0x8C0B132C, 0x803A4594, 0x803A459C },
};
#define POST_LEN 0x12
#define POST_FNV 0x277D773Bu          /* the poster's bytes, the same in 02.00 and 02.20 */
#define POST2_FNV 0xC477DA0Fu         /* the poster after it (column -6): GetKey reads the key without
                                         putting VRAM on the screen first, so HOME is never shown */
#define HOME_MAX 23                   /* HOME's start refuses positions over 22 */
#define KEY_EXE_EVENT 0x7534          /* EXE, as GetKey gives it to HOME */
static const struct home_os *home;

static u32 post_fnv(u32 post)
{
    const u8 *p = (const u8 *)post;
    u32 f = 0x811C9DC5u;
    int i;

    for (i = 0; i < POST_LEN; i++)
        f = (f ^ p[i]) * 0x01000193u;
    return f;
}

static int home_proved(const struct home_os *h, u32 post)
{
    if (!h->cursor || !post)
        return 0;
    return post_fnv(post) == POST_FNV && post_fnv(post + POST_LEN) == POST2_FNV &&
           *(const u32 *)h->lit_cursor == h->cursor && *(const u32 *)h->lit_table == h->table;
}

int home_known(void) { return home != 0; }

/* Names and main routines in HOME's table are the OS's own (in its code, under 0x80B20000) */
static int in_os(u32 a) { return a >= 0x80000000u && a < 0x80B20000u; }

int home_app_pos(const char *name)
{
    int pos, i;

    if (!home)
        return -1;
    for (pos = 0; pos < HOME_MAX; pos++) {
        const u32 *e = (const u32 *)(home->table + 32u * pos);
        const char *n = (const char *)e[0];
        if (!e[0])
            break;                            /* the end of HOME's list */
        if (!in_os(e[0]) || !in_os(e[1]))
            return -1;                        /* not the table this was proved for */
        for (i = 0; i < 16 && name[i] && n[i] == name[i]; i++)
            ;
        if (i < 16 && !name[i] && !n[i])
            return pos;
    }
    return -1;
}

int home_open(int pos)
{
    if (!home || pos < 0 || pos >= HOME_MAX)
        return -1;
    *(volatile u16 *)home->cursor = (u16)pos;
    os_target = (void *)(os[F_POSTKEY] + POST_LEN);     /* the column -6 poster (POST2_FNV) */
    ((void (*)(int, int))(void *)os_wrap)(KEY_EXE_EVENT, 0);
    return 0;
}

static int pick_os(void)
{
    const char *v = (const char *)0xA0020020;
    int i, k;
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 10 && v[k] == versions[i][k]; k++)
            ;
        if (k == 10) {
            if (!supported[i])
                return 0;
            os = tables[i];
            home = home_proved(&homes[i], os[F_POSTKEY]) ? &homes[i] : 0;
            return 1;
        }
    }
    return 0;
}

/* Called from start.S after relocation and bss clearing, with the r4 the blob
   gave: POWERON_MAGIC for the start hook's event (V1HOOKS), else anything. */
void loader_main(u32 mode)
{
    int i;

    if (!pick_os())
        return;                               /* unknown OS: touch nothing */
    if (os[F_APPINDEX])
        *(volatile u16 *)os[F_APPINDEX] = 0xFFFF;   /* OS restarts its app */
    osapp_reset();
    if (mode == POWERON_MAGIC)
        poweron_run();                        /* V1HOOKS: CUSTART.BIN's add-in, no menu */
    else
        menu_run();
    free_addins();
    for (i = 5; i <= 9; i++)
        Timer_Deinstall(i);
    DrawFrameC3(0);
    mmu_off();
    osapp_go();                               /* V1OSAPP: an add-in asked for one of Casio's apps */
}
