# Casio Unlocked loader: clean-room specification

You are writing, from scratch, the add-in launcher for the fx-CG100 jailbreak used by
Casio Unlocked. This file describes what it must do. It contains facts about the
calculator and the OS (addresses, register layouts, file formats, calling conventions)
and the exact look of our menu. It contains no code from any other project, and your
code must not come from any other project either.

## Clean-room rules (strict)

- Write every line yourself from this spec. Do not read, search for, or open any other
  add-in loader, menu or "mod" source, binary or disassembly. In particular never open:
  `~/dev/mpm-0220`, `~/dev/casio-unlocked-mpm`, `~/dev/cg100-installer`, `~/dev/cg100`,
  `~/dev/cg100-addins`, `~/dev/casio-unlocked`, `~/dev/cgdoom-cg100` (except
  `~/dev/cgdoom-cg100/toolchain/bin`, the compiler), `/tmp/rw*`, `~/.cache`, any file
  whose name contains `mpm` other than files you create, and no web searches about
  calculator loaders or "Math+ mod". Do not read git history of other repos.
- Allowed: this repo (`~/dev/cu-loader`), the toolchain binaries, system tools, and the
  two stock Casio OS images in `testdata/os/` (you may disassemble Casio's own OS code to
  confirm the facts below).
- Freestanding: do not link gint, fxlibc or any C library. Only libgcc. Write your own
  small helpers (memset/memcpy/strlen, a tiny integer formatter).
- The only remaining reference to the old name allowed in code is the `'MPM0'` signature
  word passed to add-ins (it is the add-in ABI) and the on-calculator file name `mpm.bin`
  (kept so existing installs keep working). Say so in a comment where they appear.
- Keep a log of decisions in `NOTES.md`. Commit to this local git repo as you go. Never
  push anywhere.

## Deliverables

1. `build/mpm.bin`: the loader, a flat binary (see "Loader").
2. `build/os-2.20-cu-876.bin` and `build/os-2.00-cu-875.bin`: the stock images from
   `testdata/os/` with our hook and hook blob, checksum fixed (see "Hook"). Produced by
   `tools/make-os.py STOCK OUT`, which works out the OS version itself.
3. `build.sh` (builds everything; toolchain prefix
   `~/dev/cgdoom-cg100/toolchain/bin/sh-elf-`; flags `-m4-nofpu -mb -Os -ffreestanding
   -nostdlib -fno-builtin`), `tests/run-all.sh` (runs every check below, prints a
   PASS/FAIL line per check, exits non-zero on any failure).
4. Host tests in `host/` (plain `cc`, no calculator): nav cases, the 15 rendered screens.
5. `README.md` (what it is, how to build, how to test, file layout), LGPL-3.0-or-later
   headers (LICENSE and COPYING are already here), `NOTES.md`.

Shared drawing and navigation code must be the same source files on the calculator and
on the host; only the OS stand-ins differ.

## The machine

- CPU SH4A, big-endian. GCC SH ABI: args r4-r7, return r0, r8-r14 and pr callee-saved,
  r15 stack. Cache line 32 bytes. `ocbwb @rn` writes back an operand-cache line, `icbi
  @rn` invalidates an instruction-cache line, `synco` orders.
- P1 (cached) RAM 0x8C000000-0x8CFFFFFF, P2 (uncached) mirror at 0xA0000000+. Flash
  is mapped at 0x80000000 (P1) and 0xA0000000 (P2).
- OS version string: 10 ASCII bytes at 0xA0020020 (file offset 0x20020 in an OS image).
- Screen 384 x 216, VRAM is RGB565 u16, row-major, 384 per row.
- Key matrix: the AC/ON key is bit 0 of the u16 at 0xA44B0000 (test the bit with `& 1`,
  never compare the whole word).

### MMU (SH4A UTLB)

- MMUCR at 0xFF000010, PTEH 0xFF000000, PTEL 0xFF000004, CCR 0xFF00001C.
- MMU on: write MMUCR = LRUI 0 | URB (bits 18-23) = 54 | URC (bits 10-15) = 0 | SV
  (bit 8) = 1 | TI (bit 2) = 0 | AT (bit 0) = 1. MMU off: URB = 63, SV = 1, AT = 0, rest
  0. After every MMUCR write, `icbi` on 0xA0000000 as a barrier. "Is it on" = AT bit.
- Invalidate the whole TLB: set the TI bit (bit 2) of MMUCR.
- Load one UTLB entry: set URC (MMUCR bits 10-15) to the entry number (keep the other
  bits), barrier, write PTEH = virtual page address (ASID 0), PTEL = (physical &
  0x1FFFFFFF) with V (bit 8) = 1, size bits SZ1 (bit 7) / SZ0 (bit 4) as (SZ1,SZ0): 1K=00, 4K=01, 64K=10,
  1M=11, PR (bits 5-6) =
  3, C (bit 3) = 1, D (bit 2) = 1, SH (bit 1) = 0, WT (bit 0) = 0, then `ldtlb; nop`.
  After all entries, reset URC to 0 and barrier.
- The OS crashes if any OS function is called with the MMU on, and when control goes
  back to the OS. Every OS call from the loader must go through a wrapper: if the MMU
  is on, turn it off, call, turn it back on. Before returning to the OS the MMU must be
  off.

### OS functions (call by absolute address)

Four OS versions. Column A = 01.00.0000, B = 02.00.0000, C = 02.10.0000,
D = 02.20.0000. Any other version string: the loader returns to the OS at once without
calling anything.

```
name                       A           B           C           D
malloc                     8025E0FC    80366708    803C9CCC    803CBFB0
free                       8025DEC8    803664D4    803C9A98    803CBD7C
Bdisp_PutDisp_DD           80049184    8007A2D4    8007AF9A    8007B4DE
Bdisp_AllClr_VRAM          80049560    8007A6B0    8007B454    8007B998
GetVRAMAddress             8004579A    8007569E    80076262    80076552
PrintMini                  80047288    8007718C    80077D50    80078040
MMPrintRef                 80118980    8018C220    801E4AE4    801E6D08
DrawFrameC3                80049F1C    8007B06C    8007BF9C    8007C4E0
GetKey                     8012EA7A    801D2BBA    8022B47E    8022D6A2
BFile_Open                 8023FB90    803338D0    80396338    803985FC
BFile_Close                8023FD0E    80333A4E    803964B6    8039877A
BFile_Size                 8023FDC4    80333B04    8039656C    80398830
BFile_Read                 80240082    80333DC2    8039682A    80398AEE
BFile_Block                8023FFB2    80333CF2    8039675A    80398A1E
BFile_FindFirst            80240888    803345C8    80397030    803992F4
BFile_FindNext             80240B06    80334846    803972AE    80399572
BFile_FindClose            80240C10    80334950    803973B8    8039967C
BFile_NameToStr_ncpy       80241B66    803358A6    8039830E    8039A5D2
OS_InnerWait_ms            80216F4C    8030A2DC    8036CCF8    8036EFBC
Timer_Deinstall            800B13D4    8010DEF0    8010F460    801101C8
USB_PollRX                 80258CEE    8034DA3E    803B07C6    803B2AAA
USB_ClearRX                80258D16    8034DA66    803B07EE    803B2AD2
USB_Open                   801825B0    8023EDAC    802A0860    802A2A70
USB_ForceClose             80259082    8034DDD2    803B0B5A    803B2E3E
USB_Read                   80258CC2    8034DA12    803B079A    803B2A7E
USB_Write                  80258C82    8034D9D2    803B075A    803B2A3E
BatteryIcon                8023E31C    8033207C    80394AE4    80396DA8
UpdateBatteryState         8017CAC0    80238F68    8029AA1C    8029CC2C
USBConnectPopup            800ABA08    800E7988    800E8958    800E9310
variable CurrentAppIndex   (none)      8C0AFE28    8C0B1308    8C0B1308   (u16)
```

Prototypes and behaviour:
- `void *malloc(size_t)`, `void free(void *)`: OS heap.
- `void Bdisp_PutDisp_DD(void)`: copy VRAM to the screen. `void *GetVRAMAddress(void)`.
  `void Bdisp_AllClr_VRAM(void)`: fill VRAM white (0xFFFF).
- `void PrintMini(int *x, int *y, const char *s, int mode, int xlimit, int a, int b,
  int fg, int bg, int write, int measure)`: we always pass mode 0x42 (absolute
  coordinates, transparent background), xlimit -1, a = b = 0, bg -1, write 1. With
  measure = 0 it draws at (*x, *y) and advances *x by the text width; with measure = 1
  it only advances *x. Font height 18. `MMPrintRef`: same 11 arguments and behaviour,
  the narrower font, height 16.
- `void DrawFrameC3(int c)`: sets the screen border colour; call with 0.
- `int GetKey(int *key)`: waits for a key, refreshes the screen first, stores the key
  code.
- Files. Paths are UTF-16 (one u16 per character, 0-terminated), e.g.
  `\\fls0\Foo.g3a` is the code units `\ \ f l s 0 \ F o o . g 3 a 0`.
  `int BFile_Open(const u16 *path, int mode)`: mode 1 = read only; returns fd >= 0 or a
  negative error. `int BFile_Close(int fd)`. `int BFile_Size(int fd)`: file size.
  `int BFile_Read(int fd, void *buf, int size, int pos)`: reads size bytes starting at
  absolute file offset pos; returns the count read or a negative error.
  `int BFile_Block(int fd, int offset, void **ptr)`: >= 0 on success, stores a direct
  pointer to the file's data at offset in flash. The pointer is only contiguous to the
  end of that 4 KiB file block (offsets 0x1000-aligned give a pointer to a full 4 KiB
  block). Pointers stay valid after close, until storage is written (a file may move
  after an add-in runs).
  `int BFile_FindFirst(const u16 *pattern, int *handle, u16 *found, FileInfo *info)`,
  `int BFile_FindNext(int handle, u16 *found, FileInfo *info)`,
  `int BFile_FindClose(int handle)`. found receives the bare file name (no folder),
  buffer of 0x10B u16. Return 0 = an entry, -1 = nothing matched (still call
  FindClose), -16 = end of enumeration, other negative = error.
  FileInfo is `{u16 index; u16 type; u32 file_size; u32 data_size; u32 property;
  void *address;}`; type 0 = folder.
  `void BFile_NameToStr_ncpy(char *dst, const u16 *src, int n)`: converts to ASCII;
  may leave 0xFF bytes as terminators, so replace 0xFF with 0 and force a final 0.
- `void OS_InnerWait_ms(int ms)`. `int Timer_Deinstall(int id)`.
- USB (the calculator's own USB link): `int USB_Open(short p)` with p = 0x20 returns 5
  while no host has connected yet (call it again to keep waiting). `int
  USB_PollRX(void)`: non-zero when data has arrived. `int USB_Read(u8 *buf, int size,
  short *count)`. `int USB_Write(const u8 *buf, int count)`. `int USB_ClearRX(void)`.
  `int USB_ForceClose(int one)`: pass 1.
- `void BatteryIcon(int state)` draws the battery in the status bar;
  `int UpdateBatteryState(void)` gives the state to pass.
- `void USBConnectPopup(void)`: the OS's own "connect USB" dialog (lets the user copy
  files as a USB drive); returns when done.
- CurrentAppIndex: u16 the OS uses for the running built-in app.

### Key codes (GetKey)

EXIT 30002, MENU 30003, EXE 30004, VARS 30016, UP 30018, LEFT 30020, RIGHT 30021,
DOWN 30023, SETTINGS 30037, TOOLS 30068, CATALOG 30100.

### g3a add-in files

Header 0x7000 bytes, then the code, then a 4-byte trailer. Name at 0x40 (16 bytes,
space padded, not terminated), internal name 0x60 (11), version 0x130 (10), date 0x13C
(14). Icons are 92 x 64 RGB565 big-endian: unselected at 0x1000, selected at 0x4000
(each 0x2E00 bytes, i.e. rows of 92 pixels back to back, crossing 4 KiB block
boundaries). Code size to load = file size - 0x7000. A file under 0x7002 bytes is not
an add-in.

## Hook (OS patch) and hook blob

The OS's HOME screen has a key dispatcher. At file offset 0x3A468C in 02.20 (address
0x803A468C) and 0x33F690 in 02.00 (0x8033F690) the stock code is these 12 bytes:
`92 4C 35 20 89 13 92 4A 35 20 89 10`. Read it in the stock images: it compares r5 (the
key) with 0x7571 and 0x7572 and branches to X on a match, and otherwise falls through to
Y, which tests more keys. X = 0x803A46BA (02.20) / 0x8033F6BE (02.00); Y = 0x803A4698 /
0x8033F69C. r2 is scratch there. Key 0x7574 is TOOLS on HOME.

Patch:
- Replace those 12 bytes with a jump to our blob (load the blob entry address from a
  literal and `jmp`; r2 is free; mind delay slot and 4-byte literal alignment).
- The blob lives in flash at file offset 0xB00000 (runs at 0xA0B00000, uncached). That
  area is 0xFF in stock images up to 0xB5FAB0, but keep the blob under 1 KiB
  (0xB00000-0xB003FF): the installer's self-test checks that range.
- Blob behaviour: if r5 is 0x7571 or 0x7572, jump to X. If r5 is 0x7574: save r0-r7,
  run the launch routine, restore r0-r7, jump to Y. Anything else: jump to Y. All other
  registers and the stack must be as they were.
- Launch routine: open `\\fls0\mpm.bin` read-only; if it fails, return. Get its size;
  if 0 < size <= 0x10000, read it all to 0x8C700000 with pos 0; close the file. If the
  whole file was read: for every 32-byte line of the loaded range do `ocbwb` then `icbi`,
  then call 0x8C700000 as `void f(void)`. Then return. Use the B/D column BFile
  addresses for the image's version.
- Checksum: the 4 bytes big-endian at file offset 0xB5FFF8 must equal (sum of all
  bytes in [0x20000, 0xB20000) + sum of bytes in [0xB5FEF0, 0xB5FFF8) + K) mod 2^32,
  K = 0x2FD0 for 02.00.0000, 0x0FF0 for 02.10/02.20. Check the formula on the stock
  images first (it must reproduce their stored value), then apply.
- `make-os.py`: refuse unless the image is 02.00.0000 or 02.20.0000, the 12 bytes match,
  and 0xB00000-0xB003FF is all 0xFF. Afterwards prove the output differs from stock only
  in the 12 hook bytes, the blob range and the checksum.

## Loader (`mpm.bin`)

### Start

The blob calls the first byte of the file at 0x8C700000. The loader then moves itself:
it is linked to run at 0x8C7F0000 with 64 KiB for code, data and bss together. The
first code copies the whole image (rounded up to 32 bytes) from 0x8C700000 to
0x8C7F0000, with `ocbwb` + `icbi` per destination line, and jumps to the relocated start
(so this first part must not depend on where it runs). Then: clear bss, pick the OS
table from the version string (unknown version: return), set *CurrentAppIndex = 0xFFFF
(if the version has one, so the OS restarts its app afterwards), run the menu. When the
menu exits: free everything, `Timer_Deinstall(i)` for i = 5..9, DrawFrameC3(0), MMU
off, return to the blob.

### Finding add-ins

Every time the menu (re)opens and after every launch: enumerate `\\fls0\*.g3a`. Skip
folders (type 0) and files under 0x7002 bytes. Keep up to 256, in enumeration order,
with the full path `\\fls0\` + name and the size. FindFirst returning -1 = zero add-ins;
any other error: keep what was found, remember the error code. For each add-in read the
header through BFile_Block: name, version, date from block 0, and six icon block
pointers (0x1000, 0x2000, 0x3000 unselected; 0x4000, 0x5000, 0x6000 selected). Any
failure marks the add-in unreadable and keeps the error code.

Display name: the 16-byte name with trailing spaces removed; if empty or unreadable,
the file name (after the last `\`).

### Keys in the menu

- EXIT, MENU, TOOLS: leave the menu (back to the OS).
- CATALOG: USBConnectPopup(), then rescan.
- LEFT/RIGHT/UP/DOWN: move the cursor (rules under "Look").
- VARS: details screen of the selected add-in, wait for any key, back to the menu.
- EXE: launch the selected add-in.
- SETTINGS: USB load (below).
- If a launch failed, the menu is drawn, then the error box over it; the next key only
  closes the box.
- After any launch the list is rescanned and the cursor kept (clamped to the list).

### Launching an add-in

1. If code size > 0x370000: fail with code -1001 ("It's too big").
2. Code address = (0x8C7F0000 - code size) rounded down to 64 KiB. Add-in RAM =
   0x8C160000 (512 KiB).
3. Read the code from file offset 0x7000 into the code address (BFile_Read must return
   exactly the size, otherwise fail with the returned value, or the open error).
4. Map with the TLB: entries 0..54: virtual 0x00300000 + i*64K -> code address +
   i*64K, 64 KiB pages. Entries 55..62: virtual 0x08100000 + i*64K -> 0x8C160000 +
   i*64K. Entry 63: virtual 0 -> physical 0 (flash), 4 KiB. Reset URC to 0.
   (Before mapping: invalidate the TLB with TI, then turn the MMU on.)
5. Write back every 32-byte line of the loaded code (`ocbwb`), then set CCR bits 11
   (ICI) and 3 (OCI), barrier.
6. Call virtual 0x00300000 as `int entry(int sig, u32 *info)` with sig = 0x4D504D30
   ('MPM0') and info pointing to the u32 list `1, 1, 0x10, 0x8C200000, 0x11, <code
   address>, 0` (tag/value pairs: format version 1; free RAM start; free RAM end; end).
   This exact signature and list are what existing add-ins expect.
7. On return, look at the result code:
   - 3: the add-in replaced itself: launch the same add-in again from storage.
   - 0x40 + n, n < number of add-ins: launch add-in n, and when it returns, launch the
     caller again ("home"). The caller may do this again.
   - anything else: if a "home" add-in is waiting and the one that just ran is not it,
     launch home; otherwise go back to the menu.
   Before each re-launch: MMU off, re-read that add-in's header (the file may have
   moved in flash), re-read its size with BFile_Size, then steps 1-6. If a re-launch
   fails, stop and report the failure for that add-in.
8. Back to the menu: MMU off, DrawFrameC3(0). If something failed, show the error box:
   line 1 `Can't start <display name>`, line 2 `It's too big` for -1001, otherwise
   `Error <code>`, with the warning sign.

### USB load (SETTINGS)

Draw the box with `Send the add-in over USB` / `AC: Cancel` (no sign) over the menu and
PutDisp. Loop: USB_Open(0x20) while it returns 5; each round, if AC is down:
USB_ForceClose(1), wait (25 ms steps) until AC is released, cancel; else wait 25 ms.
Then USB_ClearRX(), USB_Write the 17 bytes `USB loader ready\0`. Receive a 4-byte
big-endian size, then that many bytes of raw code (no g3a header) in 256-byte reads
straight into the code address computed as above. Each read: poll USB_PollRX with 25 ms
waits, cancelling on AC like above; then USB_Read. Then USB_ForceClose(1) and launch it
like steps 4-6. Exit codes after a USB load are ignored (back to the menu). No error
box for a USB load.

### Look (must match `golden/` pixel for pixel)

Colours RGB565. Coordinates inclusive. "fill" = solid rectangle.

- Every screen: Bdisp_AllClr_VRAM, status bar = fill (0,0)-(383,22) black, title in
  PrintMini white at y = 5, x centred: (384 - width) / 2, then
  BatteryIcon(UpdateBatteryState()). Menu title `Add-ins`.
- Grid: 4 columns x 3 visible rows of 92 x 64 cells, cell i at x = 92 * (i % 4),
  y = 24 + 64 * (i / 4 - scroll).
- Cell: rows 0-43 = the top 44 rows of the icon (selected icon if the cursor is on it,
  else unselected), rows 44-63 white. Name: display name in MMPrint black at
  y + 45, x centred in the cell: x + (92 - width) / 2; while width > 90 and length > 1,
  drop the last character.
- Unreadable cell: whole cell white, a rounded box (x+6, y+5)-(x+85, y+42) filled black
  if selected else 0xCE79, "Can't read" centred in MMPrint at y + 16 (white if selected,
  else black), then the name as above.
- Rounded fill: for each row, d = distance to the nearer of the top and bottom rows
  (0 on those rows); inset = table[d] if d < table length, else 0; fill from x0 + inset
  to x1 - inset. Box table {3, 1, 1}.
- Scrollbar only when rows > 3 (rows = ceil(n / 4)): track 190 from y = 24, thumb
  height = 190 * 3 / rows, top = 24 + 190 * scroll / rows (integer maths), fill x
  374-377 black, then the thumb's 4 corner pixels white.
- No add-ins: centred PrintMini `No add-ins` at y 96 and `Copy g3a files to the storage`
  at y 120. Storage error and no add-ins: `Can't read the storage` at 96, `Error <rc>`
  at 120.
- Cursor moves (n add-ins, col = cursor % 4, row = cursor / 4, last = n - 1, last row =
  last / 4): LEFT: cursor - 1, or last from 0. RIGHT: cursor + 1, or 0 from last.
  UP: row > 0: cursor - 4; else min(last row * 4 + col, last). DOWN: row < last row:
  min(cursor + 4, last); else col if col < n else last. `tests/nav-cases.txt` lists the
  cases to pass (seen on Casio's own HOME).
- Scroll: first visible row moves as little as possible to keep the cursor's row
  visible (3 rows).
- Error/USB box: dim rows 23-215 with a checkerboard: pixel black where x and y have the
  same parity, others untouched. Then rounded fills: shadow (28,74)-(357,155) black
  table {6,5,4,3,2,1}; border (27,72)-(355,153) black {5,4,3,2,1,1}; inside
  (29,74)-(353,151) white {5,3,2,1,1}. Text PrintMini black at x 44, or x 72 with the
  sign; two lines at y 92 and 116, one line at y 104.
- Warning sign at (41,103), 19 rows, centre column cx = 50. Row r half-width
  w = {1,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,9,8,7}[r]. Rows 0 and 18: black cx-w..cx+w.
  Other rows: red 0xF800 cx-w..cx+w, black pixels at cx-w and cx+w, then if
  m = {0,0,0,0,0,1,2,2,2,2,2,1,0,1,2,1,0,0,0}[r] > 0, white cx-m+1..cx+m-1.
- Details (VARS): status bar title = display name. Rows in MMPrint black, label at
  x 12, value at x 84, first at y 34, then +22 each: `File` (file name), `Size`
  (`<(size + 512) / 1024> KB`), `Version` (first 10 chars, only if the first char is
  not 0 or space), `Date` (first 14 chars, same rule). Unreadable: after Size, at the
  next row, `Can't read this file (error <code>)` at x 12. Bottom: MMPrint 0x8410 at
  (12, 192): `Casio Unlocked 1.0` (the golden shows an older text there; that line is
  exempt).

### Host tests

Host stand-ins for the OS calls: VRAM is a 384 x 216 u16 array; fonts are read at run
time from `testdata/os/os-2.20-stock-876.bin`:
- PrintMini font: glyph data at file offset 0x4B4E1C, index at 0x4B6040, 18 rows,
  missing glyph advance 12. MMPrint font: data 0x4BD75C, index 0x4BDE7C, 16 rows,
  missing advance 9.
- Index entry for byte c: 4 bytes at index + 4c: big-endian u16 offset into the data,
  big-endian u16 width. Width 0 = missing. Each row is 1 byte if width <= 8, else 2
  bytes (big-endian); MSB is the leftmost pixel; set bits are drawn in fg, others left
  alone. Advance = width.
- Battery stand-in (white pixels): row 1 x 5-11; row 2 x 5 and 11; row 3 x 2-5 and
  11-14; rows 4-18 x 2 and 14; row 19 x 2-14; rows 4-5 x 7-9; rows 6-16 x 5-11.
- g3a icons are big-endian: swap bytes on the host.

Scenarios (add-ins in this order: Abyss, BadApple, CGDoom, CGOS, DCGE, Duet, Maverick,
MOMENTO, NESizm, Pips, Prizoop, ProtoMin, from `testdata/g3a/`; "first 4" = the first
four; the unreadable one is `Broken.g3a`, size 40000, error -5; scroll for a screen is
computed from 0 unless said):
01 first 4, cursor 0. 02 cursor 1. 03 cursor 3. 04 first 4 + Broken, cursor 0. 05
cursor 4. 06 all 12, cursor 0. 07 all 12, DOWN three times from 0, scroll updated after
each press. 08 all 12, LEFT from 0. 09 none, rc 0. 10 none, rc -5. 11 first 4 cursor 0,
then the box `Can't start Abyss`-style line from add-in 0's display name / `It's too
big`, with sign. 12 same with `Error -5`. 13 first 4, then the USB box. 14 details of
add-in 0. 15 details of Broken (as 5th after the first 4).

Output PNG (or PPM converted with Python PIL, which is installed) and compare with
`golden/NN-*.png` exactly; for 14 and 15 ignore rows 188-215.

### Checks `tests/run-all.sh` must run

1. Build; `mpm.bin` + bss fits in 64 KiB; the relocation stub is position-independent
   (disassemble it).
2. Nav cases: all pass.
3. Screens: 15/15 pixel-identical (with the exemption).
4. make-os on both stock images: version detected, checksum formula reproduces both
   stock checksums, outputs differ from stock only in the three allowed places, the
   output checksum verifies, and the disassembled hook site + blob show the jump, the
   three key tests and the X/Y targets for that version.
5. Static review of the loader disassembly: no call to an OS address that is not
   through the MMU wrapper; the add-in call uses r4 = 0x4D504D30.
6. A host-side test of the launch logic with stand-ins (fake BFile over the g3a files,
   recorded MMU/TLB writes, a fake add-in entry returning scripted codes): checks the
   code address, the 63 TLB entries, the info list, and the 3 / 0x40+n / home rules.

Report at the end: what passed, sizes, anything in this spec you found wrong when you
checked it against the stock OS images.
