#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
# Casio Unlocked - Exam Mode checks (run from the repo root after build.sh). Everything
# here runs the stock and patched OS images' own bytes in tests/sh4.py:
#  diff   src/exam.c against the OS's IsExamMode on many random logs: whenever the OS
#         says Exam Mode, exam.c says so too (it may refuse more, never less)
#  blob   the patched image from the hook site with keys 7571/7572/7574/other, in and
#         out of Exam Mode, against the stock image: in Exam Mode TOOLS reaches Y with
#         every register and the stack as the stock OS leaves them, and no file call;
#         out of it, mpm.bin is opened, read to 0x8C700000 and called, then Y.
import ctypes
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sh4 import Cpu, Stop, record, put_log, EXAM_ON, EXAM_OFF, LOG_OFF, LOG_SLOTS, SLOT  # noqa

LIB = ctypes.CDLL('host/build/libexam.so')
LIB.exam_state.argtypes = [ctypes.c_char_p]
NAMES = {0: 'off', 1: 'on', 2: 'unknown'}

VERSIONS = [
    # name, stock, patched, IsExamMode, hook site, X, Y, BFile Open/Close/Size/Read
    ('02.20', 'testdata/os/os-2.20-stock-876.bin', 'build/os-2.20-cu-876.bin', 0x80308A8C,
     0x803A468C, 0x803A46BA, 0x803A4698, (0x803985FC, 0x8039877A, 0x80398830, 0x80398AEE)),
    ('02.00', 'testdata/os/os-2.00-stock-875.bin', 'build/os-2.00-cu-875.bin', 0x802A3F40,
     0x8033F690, 0x8033F6BE, 0x8033F69C, (0x803338D0, 0x80333A4E, 0x80333B04, 0x80333DC2)),
]
fails = 0


def check(ok, what):
    global fails
    if not ok:
        fails += 1
        print('  wrong: ' + what)


def ours(d):
    return LIB.exam_state(bytes(d[LOG_OFF:LOG_OFF + LOG_SLOTS * SLOT]))


def random_log(rng):
    recs = []
    for _ in range(rng.choice([0, 1, 2, 3, 5, 9, 40])):
        marker = rng.choice([0x0FFF] * 6 + [0xFFFF, 0x0000, 0x0FFE])
        st = rng.choice([EXAM_ON] * 4 + [EXAM_OFF] * 4 + [0x0000, 0xFFFF, 0x95FE, 0x1234])
        recs.append(record(st, rng.randrange(1, 6), marker))
    return recs


def diff(name, stock, fn, n):
    img = open(stock, 'rb').read()
    rng = random.Random(1234)
    counts = {}
    for i in range(n):
        recs = random_log(rng)
        if i == 0:
            recs = [record(EXAM_ON)] * (LOG_SLOTS)         # full: no free slot
        d = put_log(img, recs)
        cpu = Cpu(d)
        o = cpu.call(fn)
        e = ours(d)
        counts[(o, e)] = counts.get((o, e), 0) + 1
        if o == 1:
            check(e != 0, '%s log %d: OS says Exam Mode, exam.c says off' % (name, i))
        if e == 0:
            check(o == 0, '%s log %d: exam.c says off, OS says %d' % (name, i, o))
    return counts


def blob(name, stock, patched, hook, x, y, bfile):
    """Run from the hook site; return what happened."""
    out = []
    open_, close, size, read = bfile
    s_img, p_img = open(stock, 'rb').read(), open(patched, 'rb').read()
    loader = bytes(range(256)) * 34                     # 8704 bytes, a stand-in mpm.bin

    for exam in (True, False):
        for key in (0x7571, 0x7572, 0x7574, 0x7534, 0x7555):
            res = {}
            for which, img in (('stock', s_img), ('patched', p_img)):
                cpu = Cpu(put_log(img, [record(EXAM_ON if exam else EXAM_OFF)]))
                calls = []

                def bopen(c):
                    calls.append(('open', ''.join(chr(v) for v in
                                  [int.from_bytes(c.get(c.r[4] + 2 * i, 2), 'big') for i in range(15)])
                                  .rstrip('\0'), c.r[5]))
                    c.r[0] = 3

                def bsize(c):
                    calls.append(('size', c.r[4])); c.r[0] = len(loader)

                def bread(c):
                    calls.append(('read', c.r[4], c.r[5], c.r[6], c.r[7]))
                    c.put(c.r[5], loader[c.r[7]:c.r[7] + c.r[6]]); c.r[0] = c.r[6]

                def bclose(c):
                    calls.append(('close', c.r[4])); c.r[0] = 0

                def mpm(c):
                    calls.append(('mpm', c.get(0x8C700000, len(loader)) == loader))
                    for i in range(8):                  # it may use r0-r7 freely
                        c.r[i] = 0xDEAD0000 + i

                cpu.traps.update({open_: bopen, size: bsize, read: bread, close: bclose,
                                  0x8C700000: mpm})
                cpu.stops |= {x, y}
                rng = random.Random(key)
                for i in range(15):
                    cpu.r[i] = rng.getrandbits(32)
                cpu.r[5] = key
                cpu.r[15] = 0x8C0F0000
                cpu.pr, cpu.mach, cpu.macl, cpu.gbr = 0x80123456, 0x11, 0x22, 0x33
                regs0 = list(cpu.r)
                cpu.writes = []
                end = cpu.run(hook)
                regs = list(cpu.r)
                above = [a for a, n in cpu.writes if a >= 0x8C0F0000]
                res[which] = (end, regs, (cpu.pr, cpu.mach, cpu.macl, cpu.gbr), calls, above, regs0)
            s, p = res['stock'], res['patched']
            where = 'X' if p[0] == x else 'Y' if p[0] == y else hex(p[0])
            tag = '%s %s key %04X' % (name, 'exam' if exam else 'normal', key)
            check(p[0] == s[0], tag + ': patched ends at %s, stock at %X' % (where, s[0]))
            # r2 is scratch at both X and Y (the stock code loads it first there)
            same = all(p[1][i] == s[1][i] for i in range(16) if i != 2) and p[2] == s[2]
            check(same, tag + ': registers differ from stock at ' + where)
            check(not p[4], tag + ': wrote at or above the stack pointer')
            if key == 0x7574:
                want = [('open', '\\\\fls0\\mpm.bin', 1), ('size', 3),
                        ('read', 3, 0x8C700000, len(loader), 0), ('close', 3), ('mpm', True)]
                check(p[3] == want, tag + ': calls %s' % p[3])
                what = 'opens mpm.bin, reads it to 0x8C700000, calls it, then Y (in every mode)'
            else:
                check(p[3] == [], tag + ': calls %s' % p[3])
                what = 'goes to %s with no call, as stock' % where
            out.append('%s: %s' % (tag, what))
    return out


def main():
    for name, stock, patched, fn, hook, x, y, bfile in VERSIONS:
        counts = diff(name, stock, fn, 400)
        print('diff %s: 400 logs, (OS, exam.c) -> count: %s' % (
            name, ', '.join('(%d,%s) %d' % (o, NAMES[e], c) for (o, e), c in sorted(counts.items()))))
        for l in blob(name, stock, patched, hook, x, y, bfile):
            print('    ' + l)
    print('check-exam: %s' % ('FAILED (%d)' % fails if fails else 'all checks passed'))
    return 1 if fails else 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except Stop as e:
        print('check-exam: FAILED, the interpreter stopped: %s' % e)
        sys.exit(1)
