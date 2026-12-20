#!/bin/sh
# SPDX-License-Identifier: LGPL-3.0-or-later
# Build the loader (build/mpm.bin), the hook blobs, the patched OS images and the
# host test programs.
set -e
cd "$(dirname "$0")"
TC=${TC:-$HOME/dev/cgdoom-cg100/toolchain/bin/sh-elf-}
CFLAGS="-m4-nofpu -mb -Os -ffreestanding -nostdlib -fno-builtin -fno-jump-tables -Wall -Wextra"
LDFLAGS="-Wl,--no-warn-rwx-segments"
mkdir -p build host/build

# Loader. The on-calculator file name mpm.bin is kept so existing installs work.
SRC="src/calc/start.S src/calc/vbr.S src/calc/os_calc.c src/calc/hw_calc.c src/util.c src/nav.c
     src/list.c src/draw.c src/launch.c src/menu.c src/exam.c src/poweron.c src/osapp.c"
${TC}gcc $CFLAGS $LDFLAGS -T src/calc/loader.ld -Wl,-Map=build/loader.map -o build/loader.elf \
    $SRC -lgcc
${TC}objcopy -O binary -j .text -j .rodata -j .data build/loader.elf build/mpm.bin
${TC}objdump -d build/loader.elf > build/loader.dis

# Hook blobs, one per supported OS version:
# version  X          Y          BFile_Open BFile_Close BFile_Size BFile_Read
for v in "02.00 0x8033F6BE 0x8033F69C 0x803338D0 0x80333A4E 0x80333B04 0x80333DC2" \
         "02.20 0x803A46BA 0x803A4698 0x803985FC 0x8039877A 0x80398830 0x80398AEE"; do
    set -- $v
    ${TC}gcc -m4-nofpu -mb -c -o build/blob-$1.o src/blob/blob.S \
        -Wa,--defsym,TARGET_X=$2,--defsym,TARGET_Y=$3,--defsym,OPEN=$4 \
        -Wa,--defsym,CLOSE=$5,--defsym,SIZE=$6,--defsym,READ=$7
    ${TC}objcopy -O binary -j .text build/blob-$1.o build/blob-$1.bin
done

# OS hooks (src/blob/hooks.S), one per supported OS version, at 0xB01000 in the image:
# version  PowerOff   SHIFT AC site  APO site  BFile_Open BFile_Close BFile_Read
#          SPU init   SPU alloc  backlight applied, user  OS tag
#          V1HOOKS: start routine, its word, the start byte, the key event poster
for v in "02.00 0x802A2428 0x801D295C 0x80238B2C 0x803338D0 0x80333A4E 0x80333DC2 0x802363FA 0x8023650A 0x8C0AFCD8 0x8C0AFCD9 0x0200 0x803407D0 0x8033F038 0x8C0AFE24 0x801D2AFE" \
         "02.20 0x80306F50 0x8022D444 0x8029C7F0 0x803985FC 0x8039877A 0x80398AEE 0x8029A0B6 0x8029A1C6 0x8C0B11B8 0x8C0B11B9 0x0220 0x803A5840 0x803A400C 0x8C0B1304 0x8022D5E6"; do
    set -- $v
    ${TC}gcc -m4-nofpu -mb -c -o build/hooks-$1.o src/blob/hooks.S \
        -Wa,--defsym,BASE=0xA0B01000,--defsym,POWEROFF=$2,--defsym,SITE_KEY=$3 \
        -Wa,--defsym,SITE_AUTO=$4,--defsym,OPEN=$5,--defsym,CLOSE=$6,--defsym,READ=$7 \
        -Wa,--defsym,SPUINIT=$8,--defsym,SPUALLOC=$9 \
        -Wa,--defsym,LV_APPLIED=${10},--defsym,LV_USER=${11},--defsym,OS_TAG=${12} \
        -Wa,--defsym,START=${13},--defsym,SITE_START=${14},--defsym,START_FLAG=${15},--defsym,POST=${16}
    ${TC}objcopy -O binary -j .text build/hooks-$1.o build/hooks-$1.bin
done

# Patched OS images
python3 tools/make-os.py testdata/os/os-2.20-stock-876.bin build/os-2.20-cu-876.bin
python3 tools/make-os.py testdata/os/os-2.00-stock-875.bin build/os-2.00-cu-875.bin

# Host tests (same shared sources, host stand-ins for the OS)
HCFLAGS="-O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer"
SHARED="src/util.c src/nav.c src/list.c src/draw.c src/launch.c src/menu.c src/exam.c src/poweron.c src/osapp.c"
for t in nav screens launch; do
    cc $HCFLAGS -Isrc -o host/build/$t host/$t.c host/os_host.c $SHARED
done
# the Exam Mode check on its own, for tests/check-exam.py (ctypes)
cc -O1 -g -Wall -Wextra -shared -fPIC -Isrc -o host/build/libexam.so src/exam.c
echo "build ok: build/mpm.bin $(stat -c %s build/mpm.bin) bytes"
