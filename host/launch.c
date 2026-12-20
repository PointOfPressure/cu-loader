/* SPDX-License-Identifier: LGPL-3.0-or-later
 * Casio Unlocked loader - host test: launch logic with fake storage, recorded
 * MMU/TLB/cache writes and a fake add-in that returns scripted exit codes. */
#include <stdio.h>
#include <string.h>
#include "loader.h"
#include "os.h"
#include "host.h"

static int fails;
static int script[16], nscript, pos;
static const char *script_req[16];   /* V1OSAPP: what the add-in writes at tag 0x21 before that code */
static int saw_req_tag;              /* V1OSAPP: the last call's info list had tag 0x21 */
static int seq[16], nseq;
static int want_tag;        /* V1HOOKS: the info list must carry 0x20 = 1 (power-on start) */
static int black_at_call;   /* V1HOOKS: the VRAM was all black when the add-in was called */

#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  wrong: " __VA_ARGS__); printf("\n"); } } while (0)

extern char cu_vbr[];
extern char cu_fscall[];
extern int host_tlb_drops, host_mmu_on;
void cu_flash_refresh(void);
extern u32 cu_os_vbr, cu_ftable, cu_fpages, cu_furc;
u32 cu_get_vbr(void);

/* FLASH1: an add-in over 0x370000 runs from flash: its code is not read, the page table
 * holds BFile_Block's pointers, only the RAM and low entries are loaded, and it runs
 * under the loader's VBR with the table in the info list */
/* V1OSAPP: the info list's optional tags from info[i] on: 0x20 = 1 when want_tag, 0x21 = the
   hand-over request's address when HOME is known, then the end */
static int tail_ok(const u32 *info, int i)
{
    if (want_tag) {
        if (info[i] != 0x20 || info[i + 1] != 1)
            return 0;
        i += 2;
    }
    saw_req_tag = 0;
    if (host_home_known) {
        if (info[i] != 0x21 || info[i + 1] != (u32)(uptr)osapp_req)
            return 0;
        saw_req_tag = 1;
        i += 2;
    }
    return info[i] == 0;
}

/* the add-in's exit: its scripted code, after writing its scripted request (as an add-in
   would: at the address tag 0x21 gives, only if the list has it) */
static int finish(const u32 *info)
{
    const char *r = pos < nscript ? script_req[pos] : 0;
    int i;
    for (i = 0; i < OSAPP_REQ; i++)
        CHECK(osapp_req[i] == 0, "the request was not cleared before the start");
    for (i = 0; r && info[i]; i += 2)
        if (info[i] == 0x21 && info[i + 1] == (u32)(uptr)osapp_req) {   /* (a 32-bit address on the calculator) */
            memcpy(osapp_req, r, strlen(r) < OSAPP_REQ ? strlen(r) + 1 : OSAPP_REQ);
            break;
        }
    return pos < nscript ? script[pos++] : 0;
}

static int fake_flash(int f, u32 entry, u32 sig, u32 *info)
{
    u32 code = addins[f]->size - 0x7000, pages = (code + 0xFFF) >> 12;
    int i, bad = 0;

    CHECK(entry == 0x00300000 && sig == 0x4D504D30, "flash: entry %08x sig %08x", entry, sig);
    CHECK(host_read_addr == 0 || (want_tag && host_read_size == 32),   /* V1HOOKS: CUSTART.BIN's read */
          "flash: the code was read (to %08x)", host_read_addr);
    /* V1HW: a second free area, the page table's unused tail (to the loader), before 0x12 */
    CHECK(info[0] == 1 && info[1] == 1 && info[2] == 0x10 && info[3] == 0x8C200000 &&
          info[4] == 0x11 && info[5] == 0x8C7E0000 && info[6] == 0x10 &&
          info[7] == ((0x8C7E0000 + pages * 4 + 31) & ~31u) && info[8] == 0x11 && info[9] == 0x8C7F0000 &&
          info[10] == 0x12 && info[11] == 0x8C7E0000 &&
          info[12] == 0x13 && info[13] == pages && info[14] == 0x14 && info[15] == (u32)(uptr)cu_fscall &&
          tail_ok(info, 16), "flash: info list");
    CHECK(cu_get_vbr() == (u32)(uptr)cu_vbr, "flash: not under the loader's VBR");
    CHECK(cu_ftable == 0x8C7E0000 && cu_fpages == pages && cu_furc == 0,
          "flash: table %08x pages %u urc %u", cu_ftable, cu_fpages, cu_furc);
    /* (the last pages pointers: header and icon reads come before them) */
    CHECK(host_nblock >= (int)pages, "flash: %d blocks asked for %u pages", host_nblock, pages);
    for (i = 0; i < (int)pages && host_nblock >= (int)pages; i++)
        bad += cu_ftable_mem[i] != (host_block_ptr[host_nblock - pages + i] | 0x17C);
    CHECK(!bad, "flash: %d table entries are not their block's PTEL", bad);
    /* FLASH3: a refresh (after a storage write) rebuilds the table from the blocks and drops the TLB */
    {
        int drops = host_tlb_drops, nb = host_nblock;
        u32 first = cu_ftable_mem[0];
        cu_ftable_mem[0] = 0;
        host_mmu_on = 0;            /* (each of its OS calls goes through os_wrap on the calculator) */
        cu_flash_refresh();
        host_mmu_on = 1;
        CHECK(host_tlb_drops == drops + 1, "flash: refresh did not drop the TLB entries");
        CHECK(host_nblock == nb + (int)pages, "flash: refresh asked for %d blocks, not %u", host_nblock - nb, pages);
        CHECK(cu_ftable_mem[0] == (host_block_ptr[host_nblock - pages] | 0x17C) && cu_ftable_mem[0] != 0,
              "flash: refresh left entry 0 as %08x (was %08x)", cu_ftable_mem[0], first);
    }
    CHECK(host_mmu_on && host_bad_order == 0, "flash: MMU / TLB order");
    for (i = 0; i < 64; i++) {
        u32 va = 0, pa = 0, sz = 0x17C;
        if (i < 55) {
            CHECK(!host_tlb[i].set, "flash: TLB %d loaded (pages are mapped on demand)", i);
            continue;
        }
        if (i < 63) { va = 0x08100000 + (i - 55) * 0x10000u; pa = 0x8C160000 + (i - 55) * 0x10000u; sz = 0x1EC; }
        CHECK(host_tlb[i].set && host_tlb[i].pteh == va && host_tlb[i].ptel == ((pa & 0x1FFFFFFF) | sz),
              "flash: TLB %d: %08x %08x", i, host_tlb[i].pteh, host_tlb[i].ptel);
    }
    for (i = 0; i < host_nwb; i++)
        if (host_wb[i][0] <= 0x8C7E0000 && host_wb[i][1] >= 0x8C7E0000 + pages * 4)
            break;
    CHECK(i < host_nwb, "flash: page table not written back");
    CHECK(host_ccr_reset, "flash: CCR ICI|OCI not set");
    CHECK(host_os_calls_with_mmu == 0, "flash: OS called with the MMU on");
    host_tlb_invalidated = host_ccr_reset = 0;
    host_nwb = 0;
    host_nblock = 0;
    if (nseq < 16)
        seq[nseq++] = f;
    return finish(info);
}

static int fake_addin(u32 entry, u32 sig, u32 *info)
{
    int f = fs_last_read_file(), i;
    u32 code = addins[f]->size - 0x7000;
    u32 addr = (0x8C7F0000u - code) & ~0xFFFFu;

    if (code > 0x370000)
        return fake_flash(f, entry, sig, info);
    CHECK(cu_get_vbr() == 0, "RAM mode under the loader's VBR");

    CHECK(entry == 0x00300000, "entry %08x", entry);
    CHECK(sig == 0x4D504D30, "signature %08x", sig);
    CHECK(host_read_addr == addr && host_read_size == code,
          "code read to %08x (%u bytes), want %08x", host_read_addr, host_read_size, addr);
    CHECK(info[0] == 1 && info[1] == 1 && info[2] == 0x10 && info[3] == 0x8C200000 &&
          info[4] == 0x11 && info[5] == addr &&
          tail_ok(info, 6), "info list");
    for (i = 0; i < 216 * 384 && !host_vram[i]; i++)
        ;
    black_at_call = i == 216 * 384;
    CHECK(host_mmu_on, "MMU off at the add-in call");
    CHECK(host_bad_order == 0, "TLB written before TI + MMU on");
    for (i = 0; i < 64; i++) {
        u32 va, pa, sz;
        if (i < 55) { va = 0x300000 + i * 0x10000u; pa = addr + i * 0x10000u; sz = 0x1EC; }
        else if (i < 63) { va = 0x08100000 + (i - 55) * 0x10000u;
                           pa = 0x8C160000 + (i - 55) * 0x10000u; sz = 0x1EC; }
        else { va = 0; pa = 0; sz = 0x17C; }
        CHECK(host_tlb[i].set && host_tlb[i].pteh == va &&
              host_tlb[i].ptel == ((pa & 0x1FFFFFFF) | sz),
              "TLB %d: %08x %08x", i, host_tlb[i].pteh, host_tlb[i].ptel);
    }
    for (i = 0; i < host_nwb; i++)
        if (host_wb[i][0] <= addr && host_wb[i][1] >= addr + code)
            break;
    CHECK(i < host_nwb, "code not written back");
    CHECK(host_ccr_reset, "CCR ICI|OCI not set");
    CHECK(host_os_calls_with_mmu == 0, "OS called with the MMU on");
    host_tlb_invalidated = host_ccr_reset = 0;
    host_nwb = 0;
    host_read_addr = 0;
    if (nseq < 16)
        seq[nseq++] = f;
    return finish(info);
}

static void setup(void)
{
    fs_reset();
    fs_add("Abyss.g3a", "testdata/g3a/Abyss.g3a");
    fs_add("BadApple.g3a", "testdata/g3a/BadApple.g3a");
    fs_add("CGDoom.g3a", "testdata/g3a/CGDoom.g3a");
    fs_add("CGOS.g3a", "testdata/g3a/CGOS.g3a");
    fs_add_fake("Gone.g3a", 50000, 0, -3);
    fs_add_fake("Big.g3a", 0x7000 + 0x370001, -5, 0);
    fs_add_fake("Max.g3a", 0x7000 + 0x370000, -5, 0);
    fs_add_mem("Flash.g3a", 0x7000 + 0x370001 + 3 * 0x1000);           /* FLASH1 */
    fs_add_fake("Huge.g3a", 0x7000 + 0x4000 * 0x1000 + 1, 0, 0);       /* 64 MiB + 1 */
    scan_addins();
}

static void run(const char *what, int idx, const int *codes, int n, const int *want,
                int nwant, int want_fail, int want_code)
{
    int i, ok;
    if (n)
        memcpy(script, codes, n * sizeof(int));
    memset(script_req, 0, sizeof(script_req));
    nscript = n; pos = 0; nseq = 0;
    host_os_calls_with_mmu = host_bad_order = 0;
    host_nblock = 0;
    host_read_addr = 0;
    launch(idx);
    ok = nseq == nwant && pos == n;
    for (i = 0; ok && i < nwant; i++)
        ok = seq[i] == want[i];
    CHECK(ok, "%s: launched %d add-ins, used %d codes", what, nseq, pos);
    CHECK(fail_set == want_fail && (!want_fail || fail_code == want_code),
          "%s: failure %d code %d", what, fail_set, fail_code);
    CHECK(!host_mmu_on, "%s: MMU left on", what);
    CHECK(cu_get_vbr() == 0, "%s: VBR left as the loader's", what);
}

int main(void)
{
    if (host_init("testdata/os/os-2.20-stock-876.bin"))
        return 1;
    host_addin = fake_addin;
    setup();
    CHECK(addin_count == 9, "scan found %d", addin_count);
    CHECK(code_address(0x10000) == 0x8C7E0000 && code_address(0x10001) == 0x8C7D0000 &&
          code_address(0x370000) == 0x8C480000, "code_address");

#define N(a) (int)(sizeof(a) / sizeof(a[0]))
#define CASE(what, idx, codes, want) do { int c_[] = codes, w_[] = want; \
        run(what, idx, c_, N(c_), w_, N(w_), 0, 0); } while (0)
#define L(...) { __VA_ARGS__ }
    CASE("plain exit", 0, L(0), L(0));
    CASE("3 relaunches the same add-in", 0, L(3, 0), L(0, 0));
    CASE("0x40+n runs n, then home", 0, L(0x42, 0, 0), L(0, 2, 0));
    CASE("home may call again", 0, L(0x42, 0, 0x41, 0, 0), L(0, 2, 0, 1, 0));
    CASE("child replaces itself, then home", 1, L(0x40, 3, 0, 0), L(1, 0, 0, 1));
    CASE("0x40+n out of range goes to the menu", 0, L(0x40 + 9), L(0));      /* (9 add-ins) */
    CASE("big add-in (CGOS)", 3, L(0), L(3));
    { int c[] = { 0x44 }, w[] = { 0 };
      run("relaunch fails", 0, c, 1, w, 1, 1, -3);
      CHECK(!strcmp(fail_name, "Gone.g3a"), "fail name %s", fail_name); }
    /* FLASH1: over 0x370000 runs from flash; Big.g3a's blocks cannot be read */
    run("flash mode: BFile_Block's error", 5, NULL, 0, NULL, 0, 1, -5);
    CHECK(!strcmp(fail_name, "Big.g3a"), "fail name %s", fail_name);
    { int c[] = { 0 }, w[] = { 7 };
      run("over 0x370000 runs from flash", 7, c, 1, w, 1, 0, 0); }
    { int c[] = { 0x43, 0, 0 }, w[] = { 7, 3, 7 };
      run("flash, a RAM add-in, flash again", 7, c, 3, w, 3, 0, 0); }
    run("over 64 MiB: too big", 8, NULL, 0, NULL, 0, 1, ERR_TOO_BIG);
    CHECK(!strcmp(fail_name, "Huge.g3a"), "fail name %s", fail_name);
    fs_set_read_ret(1234);
    run("short read", 0, NULL, 0, NULL, 0, 1, 1234);
    { int c[] = { 0 }, w[] = { 6 };
      run("largest allowed size", 6, c, 1, w, 1, 0, 0); }

    /* V1HOOKS: the power-on start (poweron.c): CUSTART.BIN's add-in, once, with tag 0x20 */
    {
        static const struct { const char *what; char data[40]; int size; int want; } pc[] = {
            { "good: CGOS.g3a", "CUSTART1CGOS.g3a\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 32, 3 },
            { "name in another case", "CUSTART1cgos.G3A\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 32, 3 },
            { "another add-in", "CUSTART1Abyss.g3a\0\0\0\0\0\0\0\0\0\0\0\0\0", 32, 0 },
            { "31 bytes", "CUSTART1CGOS.g3a\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 31, -1 },
            { "33 bytes", "CUSTART1CGOS.g3a\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 33, -1 },
            { "bad magic", "CUSTART2CGOS.g3a\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 32, -1 },
            { "name not in the list", "CUSTART1Nope.g3a\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 32, -1 },
            { "empty name", "CUSTART1\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 32, -1 },
            { "no NUL in 24 bytes", "CUSTART1CGOS.g3aCGOS.g3aCGOS.g3a", 32, -1 },
            { "junk after the NUL", "CUSTART1CGOS.g3a\0\0\0\0x\0\0\0\0\0\0\0\0\0\0\0", 32, -1 },
            { "a name with folder chars", "CUSTART1\\CGOS.g3a\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 32, -1 },
        };
        unsigned k;
        for (k = 0; k < sizeof(pc) / sizeof(pc[0]); k++) {
            int i; unsigned before = 0, after = 0;
            setup();
            fs_add_data("CUSTART.BIN", pc[k].data, pc[k].size);
            for (i = 0; i < 216 * 384; i++) { host_vram[i] = (u16)(i * 7 + 1); before += host_vram[i]; }
            nscript = 0; pos = 0; nseq = 0; black_at_call = 0;
            host_os_calls_with_mmu = host_bad_order = 0;
            want_tag = 1;
            poweron_run();
            want_tag = 0;
            for (i = 0; i < 216 * 384; i++) after += host_vram[i];
            if (pc[k].want >= 0) {
                CHECK(nseq == 1 && seq[0] == pc[k].want, "power-on %s: launched %d (%d)", pc[k].what, nseq,
                      nseq ? seq[0] : -1);
                CHECK(black_at_call, "power-on %s: the screen was not black at the call", pc[k].what);
            } else {
                CHECK(nseq == 0, "power-on %s: launched %d add-ins", pc[k].what, nseq);
                CHECK(before == after, "power-on %s: something was drawn", pc[k].what);
            }
            CHECK(launch_tag == 0 && fail_set == 0, "power-on %s: tag %d fail %d left set", pc[k].what,
                  launch_tag, fail_set);
            CHECK(!host_mmu_on, "power-on %s: MMU left on", pc[k].what);
            printf("power-on %s: %s\n", pc[k].what, pc[k].want >= 0 ? "that add-in, once, tag 0x20 = 1, on black"
                   : "nothing started, nothing drawn");
        }
        setup();                                  /* no CUSTART.BIN at all */
        nseq = 0;
        poweron_run();
        CHECK(nseq == 0, "power-on without CUSTART.BIN: launched %d", nseq);
        setup();                                  /* FLASH1: an add-in run from flash, tag in its list */
        { static const char fl[40] = "CUSTART1Flash.g3a"; fs_add_data("CUSTART.BIN", fl, 32); }
        nseq = 0; pos = 0; nscript = 0;
        want_tag = 1;
        poweron_run();
        want_tag = 0;
        CHECK(nseq == 1 && seq[0] == 7, "power-on from flash: launched %d", nseq);
        setup();                                  /* the menu afterwards: no tag */
        { int c[] = { 0 }, w[] = { 3 };
          run("menu launch after a power-on start: no tag", 3, c, 1, w, 1, 0, 0); }
        setup();                                  /* a good file: started in every mode */
        fs_add_data("CUSTART.BIN", "CUSTART1CGOS.g3a\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 32);
        host_exam_record(0, 0x0FFF, 0x95FF);
        nseq = 0;
        want_tag = 1;
        poweron_run();
        want_tag = 0;
        CHECK(nseq == 1 && seq[0] == 3, "power-on in Exam Mode: launched %d", nseq);
        host_exam_reset();
        setup();
    }

    /* V1OSAPP: an add-in hands over to one of Casio's apps (osapp.c) */
    {
        static const struct { const char *name; int want; } ok[] = {
            { "@SSHEET", 3 }, { "@GEOM", 14 }, { "@PROBSIM", 16 }, { "@CONICS", 6 }, { "@PYTHON", 11 },
            { "@E-CON5", 17 }, { "@CALC", 0 }, { "@EXAM", 20 },
        };
        static const char *const bad[] = {
            "SSHEET", "@sheet", "@", "", "@NOPE", "@SSHEET!", "@SS HEET", "@ABCDEFGHIJKLMNO",
        };
        unsigned k;
        for (k = 0; k < sizeof(ok) / sizeof(ok[0]); k++) {
            int c[] = { OSAPP_EXIT }, w[] = { 3 };
            setup();
            osapp_reset();
            memset(host_return, 0, 32);
            host_home_opened = 0;
            nscript = 1;
            script_req[0] = ok[k].name;
            memcpy(script, c, sizeof(c)); pos = 0; nseq = 0;
            host_os_calls_with_mmu = host_bad_order = 0;
            launch(3);
            CHECK(nseq == 1 && seq[0] == w[0] && saw_req_tag, "hand-over %s: launched %d, tag %d", ok[k].name, nseq,
                  saw_req_tag);
            CHECK(osapp_pos == ok[k].want, "hand-over %s: position %d, want %d", ok[k].name, osapp_pos, ok[k].want);
            CHECK(host_home_opened == 0, "hand-over %s: HOME opened before loader_main's end", ok[k].name);
            CHECK(!host_mmu_on && fail_set == 0, "hand-over %s: MMU %d fail %d", ok[k].name, host_mmu_on, fail_set);
            osapp_go();
            CHECK(host_home_opened == 1 && host_home_pos == ok[k].want && osapp_pos == -1,
                  "hand-over %s: opened %d at %d", ok[k].name, host_home_opened, host_home_pos);
            CHECK(!memcmp(host_return, "CURTCGOS.g3a\0", 13), "hand-over %s: no return record", ok[k].name);
            CHECK(host_os_calls_with_mmu == 0, "hand-over %s: OS called with the MMU on", ok[k].name);
            printf("hand-over %s: HOME position %d, EXE posted, return record CGOS.g3a\n", ok[k].name, ok[k].want);
        }
        for (k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
            setup();
            osapp_reset();
            memset(host_return, 0, 32);
            host_home_opened = 0;
            { int c[] = { OSAPP_EXIT }, w[] = { 3 };
              memcpy(script, c, sizeof(c)); nscript = 1; pos = 0; nseq = 0;
              memset(script_req, 0, sizeof(script_req)); script_req[0] = bad[k];
              launch(3);
              CHECK(nseq == 1 && seq[0] == w[0], "bad request '%s': launched %d", bad[k], nseq); }
            osapp_go();
            CHECK(osapp_pos == -1 && host_home_opened == 0 && host_return[0] == 0,
                  "bad request '%s': handed over (%d, %d)", bad[k], osapp_pos, host_home_opened);
            printf("bad request '%s': an ordinary exit\n", bad[k]);
        }
        /* the code with no request written: an ordinary exit */
        setup(); osapp_reset(); host_home_opened = 0;
        { int c[] = { OSAPP_EXIT }, w[] = { 3 }; run("the code with no request", 3, c, 1, w, 1, 0, 0); }
        osapp_go();
        CHECK(host_home_opened == 0, "the code with no request: handed over");
        /* a request left from an earlier run is cleared before the next start (finish() checks it) */
        setup(); osapp_reset(); host_home_opened = 0;
        memcpy(osapp_req, "@SSHEET", 8);
        { int c[] = { OSAPP_EXIT }, w[] = { 3 }; run("a stale request", 3, c, 1, w, 1, 0, 0); }
        osapp_go();
        CHECK(host_home_opened == 0, "a stale request: handed over");
        /* a child started by 0x40+n hands over: its caller is not started again */
        setup(); osapp_reset(); host_home_opened = 0; memset(host_return, 0, 32);
        { int c[] = { 0x43, OSAPP_EXIT, 0 };
          memcpy(script, c, sizeof(c)); nscript = 2; pos = 0; nseq = 0;
          memset(script_req, 0, sizeof(script_req)); script_req[1] = "@PYTHON";
          launch(0);
          CHECK(nseq == 2 && seq[0] == 0 && seq[1] == 3 && pos == 2, "child hand-over: launched %d", nseq); }
        osapp_go();
        CHECK(host_home_opened == 1 && host_home_pos == 11 && !memcmp(host_return, "CURTCGOS.g3a", 12),
              "child hand-over: opened %d at %d", host_home_opened, host_home_pos);
        /* HOME not proved on this OS: no tag 0x21, the code is an ordinary exit */
        setup(); osapp_reset(); host_home_opened = 0; host_home_known = 0;
        { int c[] = { OSAPP_EXIT };
          memcpy(script, c, sizeof(c)); nscript = 1; pos = 0; nseq = 0;
          memset(script_req, 0, sizeof(script_req)); script_req[0] = "@SSHEET";
          launch(3);
          CHECK(nseq == 1 && !saw_req_tag, "HOME unknown: tag 0x21 given"); }
        osapp_go();
        CHECK(osapp_pos == -1 && host_home_opened == 0, "HOME unknown: handed over");
        host_home_known = 1;
        /* The hand-over itself has no mode check: HOME's own checks apply */
        setup(); osapp_reset(); host_home_opened = 0; memset(host_return, 0, 32);
        { int c[] = { OSAPP_EXIT }, w[] = { 3 };
          memcpy(script, c, sizeof(c)); nscript = 1; pos = 0; nseq = 0;
          memset(script_req, 0, sizeof(script_req)); script_req[0] = "@SSHEET";
          launch(3); (void)w; }
        osapp_go();
        CHECK(host_home_opened == 1 && host_return[0] == 'C', "hand-over: %d %d", host_home_opened, host_return[0]);
        printf("ordinary exits: no request, a stale one, HOME unknown; a child's hand-over; HOME's checks apply\n");

        /* the return record: the next TOOLS (menu_run) starts that add-in at once, once */
        {
            static const struct { const char *what; int fix; int want; } rc[] = {
                { "good", 0, 3 }, { "another case", 1, 3 }, { "bad sum", 2, -1 }, { "bad magic", 3, -1 },
                { "name not in the list", 4, -1 }, { "junk after the name", 5, -1 }, { "none", 6, -1 },
            };
            for (k = 0; k < sizeof(rc) / sizeof(rc[0]); k++) {
                setup(); osapp_reset(); host_home_opened = 0; memset(host_return, 0, 32);
                { int c[] = { OSAPP_EXIT };                  /* a hand-over writes the record */
                  memcpy(script, c, sizeof(c)); nscript = 1; pos = 0; nseq = 0;
                  memset(script_req, 0, sizeof(script_req)); script_req[0] = "@SSHEET";
                  launch(3); osapp_go(); }
                if (rc[k].fix == 1) {                        /* the same name, other case, sum redone */
                    u8 r[32]; u32 h = 0x811C9DC5u; int i;
                    memcpy(r, host_return, 32);
                    memcpy(r + 4, "cgos.G3A", 8);
                    for (i = 0; i < 28; i++) h = (h ^ r[i]) * 0x01000193u;
                    r[28] = (u8)(h >> 24); r[29] = (u8)(h >> 16); r[30] = (u8)(h >> 8); r[31] = (u8)h;
                    memcpy(host_return, r, 32);
                }
                if (rc[k].fix == 2) host_return[31] ^= 1;
                if (rc[k].fix == 3) host_return[3] = 'X';
                if (rc[k].fix == 4 || rc[k].fix == 5) {
                    u8 r[32]; u32 h = 0x811C9DC5u; int i;
                    memcpy(r, host_return, 32);
                    if (rc[k].fix == 4) memcpy(r + 4, "Nope.g3a", 8); else r[20] = 'x';
                    for (i = 0; i < 28; i++) h = (h ^ r[i]) * 0x01000193u;
                    r[28] = (u8)(h >> 24); r[29] = (u8)(h >> 16); r[30] = (u8)(h >> 8); r[31] = (u8)h;
                    memcpy(host_return, r, 32);
                }
                if (rc[k].fix == 6) memset(host_return, 0, 32);
                nscript = 0; pos = 0; nseq = 0;
                menu_run();                                  /* (GetKey: EXIT, after the pick) */
                if (rc[k].want >= 0)
                    CHECK(nseq == 1 && seq[0] == rc[k].want, "return %s: launched %d", rc[k].what, nseq);
                else
                    CHECK(nseq == 0, "return %s: launched %d", rc[k].what, nseq);
                { int i, z = 1; for (i = 0; i < 32; i++) z &= host_return[i] == 0;
                  CHECK(z, "return %s: the record was not erased", rc[k].what); }
                nseq = 0;
                menu_run();
                CHECK(nseq == 0, "return %s: started again by the next TOOLS", rc[k].what);
                printf("return record %s: %s\n", rc[k].what, rc[k].want >= 0 ? "TOOLS starts it once" : "the menu");
            }
            /* hand over again from the add-in TOOLS brought back */
            setup(); osapp_reset(); host_home_opened = 0; memset(host_return, 0, 32);
            { int c[] = { OSAPP_EXIT };
              memcpy(script, c, sizeof(c)); nscript = 1; pos = 0; nseq = 0;
              memset(script_req, 0, sizeof(script_req)); script_req[0] = "@SSHEET";
              launch(3); osapp_go(); }
            { int c[] = { OSAPP_EXIT };
              memcpy(script, c, sizeof(c)); nscript = 1; pos = 0; nseq = 0;
              memset(script_req, 0, sizeof(script_req)); script_req[0] = "@GEOM";
              menu_run(); }
            CHECK(nseq == 1 && osapp_pos == 14, "return then hand over again: %d %d", nseq, osapp_pos);
            osapp_go();
            CHECK(host_home_opened == 2 && host_home_pos == 14 && host_return[0] == 'C', "return then again: %d %d",
                  host_home_opened, host_home_pos);
            /* a power-on start erases it */
            setup();
            poweron_run();
            CHECK(host_return[0] == 0, "power-on: the record was kept");
            printf("return record: a second hand-over from it; erased at a power-on start\n");
            memset(host_return, 0, 32);
            osapp_reset();
        }
    }

    /* Exam Mode log no longer stops any launch: the same launch runs in every mode */
    host_exam_record(0, 0x0FFF, 0x95FF);
    { int c[] = { 0 }, w[] = { 0 };
      run("Exam Mode on: runs", 0, c, 1, w, 1, 0, 0); }
    host_exam_record(1, 0x0FFF, 0x9505);
    { int c[] = { 0 }, w[] = { 0 };
      run("Exam Mode left: runs", 0, c, 1, w, 1, 0, 0); }
    host_exam_record(2, 0x0FFF, 0x1234);
    { int c[] = { 0 }, w[] = { 0 };
      run("unknown state: runs", 0, c, 1, w, 1, 0, 0); }
    host_exam_reset();
    printf("launch: %s\n", fails ? "FAILED" : "all checks passed");
    return fails != 0;
}
