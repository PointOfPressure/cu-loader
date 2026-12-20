#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
# Check the patched OS images against the stock ones (run from the repo root after
# build.sh), independently of make-os.py: version, checksum formula on stock, only the
# allowed places changed (the TOOLS hook, the blob, the OS hooks at 0xB01000 and their
# two literal words, the checksum), output checksum, and the disassembled hook + blob.
# tests/check-hooks.py runs the OS hooks.
import os
import re
import subprocess
import sys

TC = os.environ.get('TC', os.path.expanduser('~/dev/cgdoom-cg100/toolchain/bin/sh-elf-'))
CASES = [
    # stock, output, version, K, hook offset, X, Y, BFile Open/Close/Size/Read, IsExamMode
    ('testdata/os/os-2.20-stock-876.bin', 'build/os-2.20-cu-876.bin', '02.20.0000', 0x0FF0,
     0x3A468C, 0x803A46BA, 0x803A4698, (0x803985FC, 0x8039877A, 0x80398830, 0x80398AEE),
     0x80308A8C, 0x803A3D64, 0x80306F50, (0x8022D444, 0x8029C7F0), (0x803A400C, 0x803A5840)),
    ('testdata/os/os-2.00-stock-875.bin', 'build/os-2.00-cu-875.bin', '02.00.0000', 0x2FD0,
     0x33F690, 0x8033F6BE, 0x8033F69C, (0x803338D0, 0x80333A4E, 0x80333B04, 0x80333DC2),
     0x802A3F40, 0x8033ED88, 0x802A2428, (0x801D295C, 0x80238B2C), (0x8033F038, 0x803407D0)),
]
# (then PowerOff and the two words that hold it for its off-message calls; V1HOOKS: the
# start hook's word and the start-up routine it holds in stock)
# (the last column is HOME's "may this app start" check, which asks the same IsExamMode)


def lit_l(d, pc_off):
    """Value a mov.l @(disp,pc) at file offset pc_off loads."""
    op = (d[pc_off] << 8) | d[pc_off + 1]
    if op >> 12 != 0xD:
        return None
    a = (pc_off & ~3) + 4 + (op & 0xFF) * 4
    return int.from_bytes(d[a:a + 4], 'big')


def home_asks(d, home, exam):
    """HOME's check loads a wrapper (6 bytes in) that jumps straight to exam."""
    o = home - 0x80000000
    w = lit_l(d, o + 6)                        # mov.l @(disp,pc),r2
    if w is None or d[o + 6] != 0xD2 or d[o + 10:o + 12] != bytes.fromhex('420B'):
        return False                           # ... jsr @r2
    wo = w - 0x80000000
    return lit_l(d, wo) == exam and d[wo + 2:wo + 4] == bytes.fromhex('422B')
ok_all = True


def checksum(d, k):
    return (sum(d[0x20000:0xB20000]) + sum(d[0xB5FEF0:0xB5FFF8]) + k) & 0xFFFFFFFF


def disasm(path, vma, start, stop):
    out = subprocess.check_output(
        [TC + 'objdump', '-D', '-b', 'binary', '-m', 'sh4', '-EB',
         '--adjust-vma=0x%X' % vma, '--start-address=0x%X' % start,
         '--stop-address=0x%X' % stop, path], text=True)
    return [l for l in out.splitlines() if re.match(r'^\s*[0-9a-f]+:', l)]


for stock, out, ver, k, hook, x, y, bfile, exam, home, poweroff, words, start in CASES:
    s = open(stock, 'rb').read()
    d = open(out, 'rb').read()
    problems = []
    if d[0x20020:0x2002A].decode() != ver or s[0x20020:0x2002A].decode() != ver:
        problems.append('version')
    if checksum(s, k) != int.from_bytes(s[0xB5FFF8:0xB5FFFC], 'big'):
        problems.append('formula does not reproduce the stock checksum')
    if checksum(d, k) != int.from_bytes(d[0xB5FFF8:0xB5FFFC], 'big'):
        problems.append('output checksum does not verify')
    allowed = [(hook, hook + 12), (0xB00000, 0xB00400), (0xB5FFF8, 0xB5FFFC),
               (0xB01000, 0xB02000)] + [(w - 0x80000000, w - 0x7FFFFFFC) for w in words + (start[0],)]
    so = start[0] - 0x80000000
    if int.from_bytes(s[so:so + 4], 'big') != start[1]:
        problems.append('stock start word 0x%X does not hold 0x%X' % start)
    if not 0xA0B01000 < int.from_bytes(d[so:so + 4], 'big') < 0xA0B02000:
        problems.append('start word 0x%X does not point into the hooks' % start[0])
    for w in words:
        o = w - 0x80000000
        was, now = int.from_bytes(s[o:o + 4], 'big'), int.from_bytes(d[o:o + 4], 'big')
        if was != poweroff:
            problems.append('stock word 0x%X is not PowerOff' % w)
        if not 0xA0B01000 < now < 0xA0B02000:
            problems.append('word 0x%X does not point into the hooks' % w)
    if d[0xB01000:0xB01004] != b'CUHK':
        problems.append('no hook table at 0xB01000')
    changed = [i for i in range(len(s)) if s[i] != d[i]] if len(s) == len(d) else [-1]
    outside = [i for i in changed if not any(a <= i < b for a, b in allowed)]
    if outside:
        problems.append('changed outside the allowed places at 0x%X' % outside[0])

    # hook site: mov.l literal -> r2 = 0xA0B00000, jmp @r2
    h = disasm(out, 0x80000000, 0x80000000 + hook, 0x80000000 + hook + 12)
    ht = '\n'.join(h)
    if not (re.search(r'mov\.l\s+\S+,r2\s+! a0b00000', h[0]) and 'jmp\t@r2' in h[1]):
        problems.append('hook site is not a jump to 0xA0B00000:\n' + ht)

    # blob: four key tests, then X on 7571/7572, the launch on 7574 (TOOLS) and 75f7 (V1HOOKS:
    # the start hook's event), Y otherwise, BFile calls
    b = disasm(out, 0xA0000000, 0xA0B00000, 0xA0B00400)
    bt = '\n'.join(b)
    keys = re.findall(r'mov\.w\s+\S+,r2\s+! (75\w\w)\n.*cmp/eq\s+r2,r5\n.*\s(b[tf])\s+(0x[0-9a-f]+)', bt)
    if [kk[0] for kk in keys] != ['7571', '7572', '7574', '75f7']:
        problems.append('key tests %s' % keys)
    else:
        def jump_target(addr):
            """Literal loaded into r2 by the instruction at addr, then jmp @r2."""
            for i, l in enumerate(b):
                if l.strip().startswith('%x:' % addr):
                    m = re.search(r'mov\.l\s+\S+,r2\s+! ([0-9a-f]+)', l)
                    if m and 'jmp\t@r2' in b[i + 1]:
                        return int(m.group(1), 16)
            return None
        tx1, tx2 = jump_target(int(keys[0][2], 16)), jump_target(int(keys[1][2], 16))
        ty = jump_target(int(keys[3][2], 16))
        if not (keys[0][1] == keys[1][1] == keys[2][1] == 'bt' and keys[3][1] == 'bf'):
            problems.append('branch sense')
        # TOOLS's bt lands where 75f7's test falls through: the same launch path
        m75 = re.search(r'\n\s*([0-9a-f]+):.*\sbf\s+' + keys[3][2] + r'\n\s*([0-9a-f]+):', bt)
        if not m75 or int(m75.group(2), 16) != int(keys[2][2], 16):
            problems.append('TOOLS and the start event do not share the launch path')
        if tx1 != x or tx2 != x:
            problems.append('X target %s, want %X' % (tx1, x))
        if ty != y:
            problems.append('Y target %s, want %X' % (ty, y))
    for f in bfile:
        if '! %x' % f not in bt:
            problems.append('BFile address %X missing from the blob' % f)
    # The blob itself never asks IsExamMode: it launches the loader in every mode.
    # HOME's own may-this-app-start check still asks it (the OS's check).
    if '! %x' % exam in bt:
        problems.append('blob still holds IsExamMode %X' % exam)
    hk = '\n'.join(disasm(out, 0xA0000000, 0xA0B01000, 0xA0B02000))
    if '! %x' % exam in hk:
        problems.append('OS hooks still hold IsExamMode %X' % exam)
    if not home_asks(s, home, exam):
        problems.append('HOME (0x%X) does not ask IsExamMode 0x%X' % (home, exam))
    if '! 8c700000' not in bt:
        problems.append('load address 0x8C700000 missing')
    if 'mova' not in bt:
        problems.append('path not loaded with mova')
    blob_len = max(i for i in range(0xB00000, 0xB00400) if d[i] != 0xFF) - 0xB00000 + 1
    ok = not problems
    ok_all &= ok
    print('%s make-os %s: version %s, stock checksum reproduced, %d bytes changed '
          '(hook, blob %d bytes, OS hooks, 3 words, checksum), hook jumps to 0xA0B00000, blob tests '
          '7571/7572 -> X %X, 7574 and 75f7 -> launch (r4 0 or CUPW), else Y %X%s' %
          ('PASS' if ok else 'FAIL', ver[:5], ver, len(changed), blob_len, x, y,
           '' if ok else ': ' + '; '.join(problems)))
sys.exit(0 if ok_all else 1)
