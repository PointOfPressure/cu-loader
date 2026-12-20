# Casio Unlocked loader

The add-in launcher for the fx-CG100 jailbreak used by Casio Unlocked, written from
`SPEC.md`. Press TOOLS on the HOME screen of a patched OS and the loader shows a 4 x 3
grid of the `.g3a` add-ins in the storage; EXE starts one.

Part of [Casio Unlocked](https://casio-unlocked.pages.dev/). The installer is
[casio-unlocked](https://github.com/PointOfPressure/casio-unlocked) (its
`tools/make-storage-patch.py` is the 15 MB storage unlock, applied on top of the images
built here), and the CG100+ add-in is [cg100-plus](https://github.com/PointOfPressure/cg100-plus).
This tree builds, byte for byte, the OS images and `mpm.bin` that Casio Unlocked 1.0.2 ships.

CASIO's OS is not included. Put the stock images in `testdata/os/` yourself
(`os-2.20-stock-876.bin`, `os-2.00-stock-875.bin`, taken from CASIO's own OS updater).

Two parts:

- **Hook + hook blob** (`src/blob/blob.S`, `tools/make-os.py`): a 12-byte patch in the
  HOME key dispatcher jumps to a small blob in free flash (0xA0B00000). On TOOLS the
  blob reads `\\fls0\mpm.bin` to 0x8C700000 and calls it; every other key goes back to
  the stock code.
- **No mode check**: the blob, OS hooks and loader never ask CASIO's Exam Mode; TOOLS,
  the loader and every hook run the same in and out of it. HOME's own check is Casio's
  and untouched (NOTES.md, "Exam Mode").
- **Loader** (`build/mpm.bin`): relocates itself to 0x8C7F0000, shows the menu, loads
  add-ins into RAM, maps them at 0x00300000 with the TLB and calls them. It can also
  receive an add-in over USB (SETTINGS). The file keeps the name `mpm.bin` so existing
  installs keep working.

## Build

Needs the SH toolchain at `~/dev/cgdoom-cg100/toolchain/bin/sh-elf-` (override with
`TC=...`), Python 3 and a host `cc`.

    ./build.sh

Produces `build/mpm.bin`, `build/blob-02.00.bin`, `build/blob-02.20.bin`,
`build/os-2.20-cu-876.bin`, `build/os-2.00-cu-875.bin` and the host test programs in
`host/build/`. To patch another stock image: `tools/make-os.py STOCK OUT` (02.00.0000
and 02.20.0000 only; it checks the hook bytes, the free blob area and the checksum
formula first, and proves afterwards that only the hook, the blob and the checksum
changed).

## Test

    tests/run-all.sh

Prints one PASS/FAIL line per check and exits non-zero on any failure (full log in
`build/run-all.log`):

1. build; `mpm.bin` + bss fits in 64 KiB; the relocation stub is position-independent
2. cursor cases in `tests/nav-cases.txt`
3. the 15 screens in `golden/`, rendered on the host, pixel-identical
4. both patched OS images: version, checksum, changed bytes, disassembled hook and blob
5. disassembly review: every call goes to the loader itself (OS calls only through the
   MMU wrapper); the add-in call passes r4 = 0x4D504D30
6. launch logic on the host with fake storage, recorded TLB/MMU/cache writes and a fake
   add-in returning scripted exit codes (in and out of Exam Mode)
7. Exam Mode (`tests/check-exam.py`): the patched blobs run in both modes in a small SH-4
   interpreter (`tests/sh4.py`) straight from the images, and launch the same in each

Rendered screens end up in `out/NN.png`; `python3 tests/compare.py -v` lists differing
pixels.

## Layout

    src/            shared by the calculator and the host
      os.h          OS calls and hardware hooks the shared code uses
      loader.h      shared state and functions
      list.c        finding add-ins, reading g3a headers
      nav.c         cursor and scroll rules
      draw.c        every screen (menu, boxes, warning sign, details)
      launch.c      loading, TLB mapping, exit codes, USB load
      exam.c        Exam Mode log reader (host test helper only; the loader asks no mode)
      menu.c        the menu loop
      util.c        memset/memcpy/strlen/integer formatting
    src/calc/       calculator only
      start.S       self-relocation, OS call wrapper (MMU off), add-in call
      os_calc.c     OS address tables, OS call stubs, loader_main
      hw_calc.c     MMU, TLB, cache, AC key
      loader.ld     link at 0x8C7F0000, 64 KiB
    src/blob/blob.S hook blob (assembled once per OS version)
    tools/make-os.py
    host/           host stand-ins for the OS (fonts read from the stock image) and tests
    tests/          run-all.sh, nav cases, screen compare, static checks
    golden/         reference screens
    testdata/       stock OS images and sample add-ins (not committed)

## License

LGPL-3.0-or-later (see `LICENSE` and `COPYING`).
