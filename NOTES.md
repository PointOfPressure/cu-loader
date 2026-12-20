# Notes and decisions

## Facts checked against the stock images (testdata/os)

- Version strings at 0x20020: `02.00.0000`, `02.20.0000`.
- Hook bytes `92 4C 35 20 89 13 92 4A 35 20 89 10` at 0x3A468C (02.20) and 0x33F690
  (02.00). Disassembled: `mov.w` literals 0x7571 / 0x7572, `cmp/eq r2,r5`, `bt` to
  0x803A46BA / 0x8033F6BE (X); fall-through 0x803A4698 / 0x8033F69C (Y). X starts with
  `mov.l ...,r2` and Y with `mov.w ...,r2`, so r2 is indeed scratch. The dispatcher's
  key list (7571 7572 7533 7534 7536 7531 7555) does not contain 0x7574.
- Checksum formula reproduces both stock values (0x6D815A69 for 02.00 with K 0x2FD0,
  0x67A3A6DB for 02.20 with K 0x0FF0). 0xB00000-0xB5FAAF is all 0xFF in both.
- Every B and D column OS address starts a function (prologue after an rts/literal);
  CurrentAppIndex (0x8C0AFE28 / 0x8C0B1308) appears 10 times in each image's literal
  pools. Columns A and C cannot be checked: no 01.00 / 02.10 images here.
- Font offsets are right: the host renderer using them is pixel-identical to golden/.

## Spec points that were wrong or loose

- Check 6 says "the 63 TLB entries"; the mapping in Launching step 4 is 64 entries
  (0-54, 55-62, 63). The host test checks all 64.
- Golden 14/15 show an older footer text (exempt, as the spec says).
- Launching step 5 sets CCR.OCI, which on SH-4A drops every operand-cache line without
  writing it back. Open question: if the OS runs P1 copy-back, dirty lines of the
  stack and of the loader's data are lost there too. I write back the info list as
  well as the code before OCI (cheap, harmless); the stack is left as the spec says.
  Not checked on hardware (none attached).

## Decisions where the spec is silent

- OS call wrapper (`os_wrap`, start.S): the C stubs store the OS address in
  `os_target` and tail-call `os_wrap`, which saves pr and the MMU state in static
  words (not on the stack), so the caller's stack arguments (PrintMini has 11) reach
  the OS untouched. Not reentrant; the OS never calls back into the loader.
- `addin_call` saves r8-r14 and pr itself in case an add-in is careless.
- The blob also saves pr, mach, macl and gbr around the launch routine (only "r0-r7"
  is required, but "all other registers as they were" needs pr at least).
- BFile_FindClose is called when FindFirst returned 0 or -1 (a handle exists); after
  another error there is no handle to close.
- Launch with BFile_Size < 0x7002 (file shrank since the scan): fail with the size if
  negative, else -1.
- USB load with a size of 0 or over 0x370000: close USB, back to the menu, no box.
- "home": the add-in that returned 0x40+n becomes home (the most recent caller).
- A header re-read failure before a re-launch does not stop the launch; opening the
  file in step 3 reports the real error.
- Display names are cut to 63 characters in buffers (cell names, error box); cell
  names are shortened further to 90 pixels as the spec says.
- Built with `-fno-jump-tables` so the static call check has no computed branches.

## Tests

- Host fakes give each BFile_Block pointer its own allocation that ends at the 4 KiB
  block boundary, and the host tests run under AddressSanitizer, so reading an icon
  across a block with a single pointer would be caught.
- Static call check (tests/check-loader.py): a small data-flow pass over each
  function's disassembly tracks register values through literal loads, copies and
  stack spills over all branches; every jsr/jmp target must be a literal address in
  the loader. Mutation-tested: a direct call to an OS address fails it.
- The launch test was mutation-tested too (wrong exit-code rule, wrong TLB size bits).

## Exam Mode

The hook blob, the OS hooks and the loader ask no mode: TOOLS opens the loader menu, the power-off and start hooks run,
and add-ins start in Exam Mode just as outside it. (An earlier build had a lock here; it was removed on 18 Dec 2026.)
HOME's own "may this app start" check is Casio's and untouched.

Guards that keep it so:
- `tests/check-os.py` and `tests/check-loader.py` fail if the blob, the OS hooks or the loader ask the OS's check or
  read the mode again. `make-os.py` refuses an OS image whose own Exam Mode code is not the one that was tested.
- `tests/check-exam.py` runs the stock and patched images from the hook site for 5 keys in both modes: same end address,
  same registers (r2 is scratch at X/Y), nothing written at or above the stack pointer, and the same launch in every mode.
- `src/exam.c` is a reader kept for the host tests only.

How the OS stores the mode, and the functions that change it, are left out of this repository on purpose.

The loader runs only on 02.00.0000 and 02.20.0000, where all of this was tested; 01.00 and 02.10 return at once.

## OS hooks (v1pwr, 16 Dec 2026)

15 Dec: CG100+'s power-off screen must also show when the calculator is
switched off outside CG100+, through a hook in this image, so users reflash once
for 1.0.0. src/blob/hooks.S; tools/make-os.py places it; tests/check-hooks.py
runs it (run-all.sh step 8); cg100-addins cgos/tests/v1pwrtest.py runs CG100+'s
payload through it.

### The table (layout 1, fixed: later hooks take free slots, nothing moves)

At file offset 0xB01000 (0xA0B01000), after the TOOLS blob's area (0xB00000-0xB003FF,
where the installer's storage patch also uses 0xB00300-0xB00317):

    +0   'CUHK'
    +4   u16 layout (1), u16 slots (16)
    +8   u32 OS tag (0x0220 / 0x0200)
    +12  u32 offset of the hook file's name (UTF-16, \\fls0\CUHOOKS.BIN) from the table
    +16  16 slots x 16 bytes: u16 id (0xFFFF free), u16 flags, u32 site (the patched
         literal word), u32 stock (its stock value), u32 entry (its value now)

Ids: 1 = power-off (flags bit 0: Auto Power Off, else SHIFT AC), 2 = start (v1hooks,
below). Slots 0-2 are used; 3-15 are erased flash. An add-in finds the table by its magic, the layout and
the OS tag, and a hook by its id; a later layout adds ids (and code after the table,
inside 0xB01000-0xB01FFF), never moves one.

Rules for a hook (make-os.py proves each): the site is a literal word that holds a
proven routine (PowerOff: the same FNV-1a CG100+ checks, lib/power.c) and is loaded
by exactly one mov.l in the image, which is followed by a jsr of that register with
mov #1,r4 in its delay slot. Only literal words change, never an instruction; the
output differs from stock only in the TOOLS hook, the blob area, the hook area, the
hooked words and the checksum.

    02.20: PowerOff 0x80306F50; SHIFT AC 0x8022D444 (mov.l 0x8022D2CE, in GetKey),
           Auto Power Off 0x8029C7F0 (mov.l 0x8029C5EE, the key loop)
    02.00: PowerOff 0x802A2428; 0x801D295C (0x801D27E6), 0x80238B2C (0x8023892A)

Left stock on purpose: HOME's start-up PowerOff(1) (0x803A4B70, after the storage
check), the modal loops' (0x801E2A14, 0x801F6AC0), every PowerOff(0) call (the
dead-battery off 0x8029CD0C and others) and the syscall wrapper (0x8015411C).

### The file (written by an add-in, CG100+'s oshook.c; big-endian)

    +0   'CUHF', u16 layout (1), u16 n (1..8), u32 0, u32 0
    +16  n entries x 32: u16 id, u16 flags, u32 offset, u32 size, u32 link,
         u32 entry, u32 FNV-1a 32 of the size bytes, 8 bytes 0

### The power-off stub

PowerOff(r4 != 1), a cable in (port 0xA4050162 bit 1: no file is opened with USB
or a charger), no file or any check failing (in Exam Mode too): the
stock PowerOff, every register as the OS called with. Else it takes the scratch the
OS's own off message takes at this moment (0x8030753E on 02.20: SPU init(1), a
0x23800 block, the VRAM's 0x28800 bytes kept in that block + XRAM 0xE5007000 +
YRAM 0xE5017000 + ILRAM 0xE5200000; the stock message overwrites all four and
never powers the SPU down), reads the payload into the VRAM's memory (link must be
0x8C000000, size <= 0x28800, entry inside it, even), closes the file, masks every
interrupt (SR.IMASK 15: no OS timer may draw into the VRAM under the payload),
checks the sum, invalidates the instruction cache, purges the operand cache and
calls entry(context) through P1:

    context: u32 32, u16 abi 1, u16 id, u32 flags, u32 OS tag, u32 r4,
             u32 area start (0x8C000000), u32 area end (+0x28800), u32 payload size

Then SR back, the cache purged, the VRAM put back byte for byte, and r0 = 0:
PowerOff(0) (applied backlight level set to the user's first, as lib/power.c
does), else PowerOff(1). PowerOff(0) and PowerOff(1) reach the same sleep step
(0x80306C64 on 02.20; v1pwrtest.py runs both with their calls stood in).

## Start hook (v1hooks, 17 Dec 2026)

17 Dec: more OS hooks for 1.0.0. CG100+'s "Start in CG100+" used to need the
loader menu (CUSTART.BIN read by mpm.bin when TOOLS was pressed); now a cold start
of the OS opens it with no key. Table id 2, slot 2.

### The site

The OS's start-up (02.20 0x803A3F18) runs the system start, then setjmp(main)
(0x803C8E64, buffer 0x8C0B11C4) and calls the start routine with r4 = setjmp's value
and the start byte (0x8C0B1304) set from r7 in the jsr's delay slot; then HOME's
endless loop. longjmp(main) comes back with 1 (the start-up's own error recovery,
0x803A4018, which calls the same routine with byte 1) or 2 (HOME from an app). Only
value 0 with byte 0 is a power-on.

    02.20: routine 0x803A5840, word 0x803A400C (loaded at 0x803A3F70, byte 0),
           byte 0x8C0B1304, key poster 0x8022D5E6 (jmp 0x8029C938)
    02.00: routine 0x803407D0, word 0x8033F038 (loaded at 0x8033EF7C byte 0 and
           0x8033EFA8 byte 1: the recovery shares the word), byte 0x8C0AFE24,
           poster 0x801D2AFE (0x80238C74)

make-os.py proves the routine and the poster by FNV-1a (START_FNV, POST_FNV), the
word's loads at exactly those pcs, each followed by a jsr with mov.b r7,@r1 in its
delay slot, and the poster's literal target.

### The stub (start_hook in hooks.S)

Calls the stock routine first with r4-r7 as the OS gave, keeps its r0. Then nothing
more unless value 0, byte 0, no cable (port 0xA4050162 bit 1), and
CUHOOKS.BIN (read-only, header + 8 entries, closed at once) is a good layout-1 file
holding an entry with id 2. Then it posts key 0x75F7 (the poster with r5 = 0) and
returns the routine's r0. The entry's payload fields are not used; id 2 is only a
switch.

### The TOOLS blob and the loader

HOME's key dispatcher gets 0x75F7 from GetKey like any key. The blob treats it as
TOOLS (same mpm.bin load, no mode check) but calls loader_main with r4 =
'CUPW' (0x43555057; TOOLS gives 0). start.S passes the blob's r4 through relocation.
loader_main('CUPW') runs poweron_run() instead of the menu: CUSTART.BIN must be 32
bytes, "CUSTART1", a non-empty NUL-terminated NUL-padded name with no folder chars
that matches an add-in (any case); the screen is filled black (HOME was drawn for
one frame: ~25 ms in the emulator) and the add-in launched with info tag 0x20 = 1
(after the list's other tags; add-ins that do not know it skip it). Anything wrong:
nothing drawn, back to Casio HOME. Leaving the add-in returns to Casio HOME, not
the menu. An old mpm.bin (no 'CUPW') with the new image shows the loader menu.

Tests: check-hooks.py start_checks (15 cases per image, and the OS's call sites
stepped in sh4.py), check-os.py (blob's 0x75F7 path), host/launch.c (power-on
cases, run-all.sh step 6). The real OS in the private emulator: see cg100-addins
REPORT-v1hooks.md.

## Hand-over to Casio's apps (v1osapp, 18 Dec 2026)

18 Dec: CG100+'s HOME opens Casio's own app for the apps CG100+ doesn't build
(Spreadsheet, Geometry, Prob Sim, Conic Graphs, Python, E-CON5). The OS is still
there under the loader, so an add-in can ask for one of its apps as it ends. No OS
image change: the OS images are byte for byte v1hooks' (same sha256).

### The add-in's side

Info tag 0x21 = the address of a 16-byte buffer in the loader's bss (P1). It is in the
list only when HOME is proved (below); it is cleared before each launch, so a request
never outlives the add-in that wrote it. The add-in writes "@NAME" with its NUL, the
OS's own name of the app (the ROM app table, 02.20 0x8072A5BC: @CALC @STAT @DIST
@GRAPH @RECUR @EQUA @BASEN @MEMORY @SYSTEM @PYTHON @EXAM @INEQU @SSHEET @DYNA @CONICS
@FINANCE @GEOM @3DGRAPH @PROBSIM @DBASE @E-CON5), and returns OSAPP_EXIT = -0x4F.
osapp_take() checks '@' then A-Z 0-9 '-', 2 to 15 chars with the NUL inside.

The code is -79 because gint keeps main()'s value as an int8_t (gint-cu start.c,
gint_exitcode): 0x4F53 came back as 0x53, and the loader showed its menu. It is
neither 3 nor 0x40+n, so an older loader takes it as an ordinary exit (its menu).
A child started with 0x40+n can ask too: the home add-in is then not started again.

### How the OS opens it

HOME's RAM app table (02.20 0x8C0B132C, 02.00 0x8C0AFE4C) holds the apps in the
Country's order, 32-byte entries, the name pointer first, a null entry after the
last. home_app_pos() finds the name there (at most 23 entries; name and main
pointers must be in the OS's ROM). With the MMU off, home_open() writes HOME's
cursor (u16 02.20 0x8C0B130C, 02.00 0x8C0AFE2C) and posts EXE (0x7534) with the
poster right after the start hook's, r5 = 0 (02.20 0x8022D5F8, 02.00 0x801D2B10:
column -6). GetKey takes a column -5/-6 event without putting VRAM on the screen
first (0x8022D890), so Casio's HOME is never shown: CG100+'s last frame stays until
the app draws its own. With the start hook's poster (column -2) HOME showed for
about 0.4 s in the emulator between the two. The loader returns,
HOME's key loop reads EXE and starts the app at its cursor exactly as a user's EXE:
0x803A403C (02.20) -> 0x803A3D64, HOME's own may-it-start check (IsExamMode and the
per-kind list) -> longjmp(main, 2). Casio's HOME afterwards has its cursor on the
app, as after opening it by hand.

home_proved(): the start hook's poster's 0x12 bytes hash to FNV-1a 0x277D773B and the
next 0x12 bytes (the poster used) to 0xC477DA0F (the same in both versions), and
HOME's code loads both addresses from its own literal words (02.20 0x803A4594 =
0x8C0B130C, 0x803A459C = 0x8C0B132C; 02.00 0x8033F598, 0x8033F5A0). 01.00 and 02.10
have no poster entry: no tag 0x21.

osapp_go() itself has no mode check: it posts whenever HOME is known, and HOME's
own check runs on the EXE.

### Back into the add-in with TOOLS

After the post the loader writes a return record: 32 bytes at P2 0xAC7FFFE0, the top
of RAM ("CURT", the add-in's file name NUL-padded to 24 bytes, FNV-1a of the 28
bytes before it). loader.ld asserts the bss ends below it. The next TOOLS
(menu_run) takes it first: magic, sum, padding and a name in the list (any case),
then erases it either way and launches that add-in once; afterwards the menu as
usual. A power-on start erases it. In the emulator it survived every one of the six
apps, Python with its whole heap used (9**9999: MemoryError). A file name of 24
chars or more gets no record (TOOLS shows the menu).

### A key the add-in leaves held

Found in the emulator: when the add-in calls the OS (gint's world switch, e.g. a file
save on the way out) while a key is still down, the OS's keyboard driver runs in the
call and records that key as a press (02.20 0x8C0788C0 col/row); the app HOME then
opens takes it as its first key (FRAC drew a fraction mark in Spreadsheet, EXE
opened its Select Type). The loader can't clear it without poking the driver, so
the add-in waits until every key is up before it ends (CG100+: lib/keys.c's
key_wait_release() before its save).

Tests: host/launch.c (8 good names, 8 bad requests, no request, a stale request, a
child's request, HOME unknown, Exam Mode, 7 return-record cases, a second
hand-over from the returned add-in, a power-on start erasing the record), run-all.sh
step 6. The real OS 02.20 in the private emulator: cg100-addins tests/v1osapptest.py
and REPORT-v1osapp.md. 02.00 is checked on the host only (no 02.00 emulator).
## V1HW: RAM (17 Dec 2026)

17 Dec: every safely free byte to add-ins for 1.0.0. Facts from the images
(cg100-addins cgos/tests/v1hwtest.py checks them on all four images) and the private
emulator:

    0x8C000000-0x8C160000  cleared at cold boot: the OS's data and its stack (the
                           add-in runs on it: r15 0x8C15FDA8 in HwBig)
    0x8C160000-0x8C1E0000  the add-in's user RAM (eight 64 KiB pages, UTLB 55-62)
    0x8C1E0000-0x8C4F0000  the OS's per-app scratch: a bump pointer [0x8C0A19AC]
                           from 0x8C1E0000, cleared at each app start (02.20
                           0x802B5AAE). The running app holds its bottom: HOME
                           0x8C1E0000-0x8C1E2C00, the Add-ins app (us, while an
                           add-in runs) 0x8C1E0000-0x8C1EB000. Never handed out.
    0x8C200000-...         free RAM (tag 0x10/0x11) to the code or the page table
    0x8C7E0000             the page table (flash mode)
    0x8C7F0000             the loader

No OS code names RAM at or above 0x8C4F0000 (other than 0x8C4F0000 itself).

What changed: in flash mode a second 0x10/0x11 pair gives the add-in the page
table's unused tail (table + pages*4, rounded up to 32, to 0x8C7F0000: about 59 KiB
for the CG100+ giac build). gint names it _ld2 (gint-cu v1hw; older gint calls every
area _ld1 and finds the first).

What was tried and taken back: the user RAM as one 1 MiB page at 0x8C200000, free RAM
from 0x8C300000 and a second area at the old user RAM. Add-ins rely on the old map:
gpSP, Gba and MarioKart use 0x8C200000-0x8C6F58A0 as their ROM buffer by address, JTMM
names 0x8C160000 (its user RAM's physical address), KhiCAS links data at 0x8C2xxxxx
(literal scan of 60 g3a files on the TR). The move also gave no heap (the 1 MiB page
came out of the free RAM). A gint-cu v1hw add-in linked past 512 KiB moves its own
user RAM to a 1 MiB page instead (gint-cu src/kernel/start.c), so the map every other
add-in sees is the old one.
