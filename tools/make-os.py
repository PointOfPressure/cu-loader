#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
# Casio Unlocked - add the TOOLS hook, the hook blob and the OS hooks (layout 1) to a
# stock fx-CG100 OS image.
# Usage: make-os.py STOCK OUT   (needs build/blob-<version>.bin and
#        build/hooks-<version>.bin from build.sh)
import os
import struct
import sys

STOCK_HOOK = bytes.fromhex('924C3520891392 4A35208910'.replace(' ', ''))
BLOB_OFF, BLOB_MAX = 0xB00000, 0x400
CSUM_OFF = 0xB5FFF8
# The OS hooks (src/blob/hooks.S): a fixed table and their code at 0xB01000. The
# installer's storage patch uses 0xB00300-0xB00317 (in the blob's area), not this.
HOOKS_OFF, HOOKS_MAX = 0xB01000, 0x1000
HOOKS_LAYOUT, HOOKS_SLOTS = 1, 16
# Per version: the OS's PowerOff, sha256 of its 0x4D0 / 0x4AC bytes (the same bytes
# CG100+ checks by FNV-1a, lib/power.c), and the two literal words that hold PowerOff
# for its off-message calls: GetKey's SHIFT AC, the key loop's Auto Power Off.
POWEROFF = {
    '02.00.0000': (0x802A2428, 0x4AC, 0x801D295C, 0x80238B2C),
    '02.20.0000': (0x80306F50, 0x4D0, 0x8022D444, 0x8029C7F0),
}
VERSIONS = {
    # version: (hook file offset, checksum constant K, the OS's IsExamMode)
    '02.00.0000': (0x33F690, 0x2FD0, 0x802A3F40),
    '02.20.0000': (0x3A468C, 0x0FF0, 0x80308A8C),
}
# The OS's own Exam Mode code (NOTES.md, Exam Mode). Neither the blob nor the hooks call it; an image where it is not
# byte for byte the tested one is refused.
EXAM_CODE_SHA256 = 'ba3eae7b3ebbd936baffc74b4e6f478ad5fb8686801bebefecda285b29988fcb'


def exam_code_problems(d, fn):
    """Why fn (an IsExamMode address) is not the proven Exam Mode code, or []."""
    import hashlib
    o = fn - 0x80000000
    out = []
    if hashlib.sha256(d[o - 0x118:o + 0x2E]).hexdigest() != EXAM_CODE_SHA256:
        out.append('Exam Mode code at 0x%X is not the proven one' % fn)
    lits = set()
    for pc in range(o - 0x118, o + 0x2E, 2):
        op = (d[pc] << 8) | d[pc + 1]
        if op >> 12 == 0xD:
            a = (pc & ~3) + 4 + (op & 0xFF) * 4
            lits.add(struct.unpack('>I', d[a:a + 4])[0])
    for want in (0xA0B20000, 0x95FF):     # the log in flash, the "on" value
        if want not in lits:
            out.append('Exam Mode code does not load 0x%X' % want)
    return out


def fnv1a(b):
    h = 0x811C9DC5
    for x in b:
        h = ((h ^ x) * 0x01000193) & 0xFFFFFFFF
    return h


POWEROFF_FNV = {'02.00.0000': 0xE49F7510, '02.20.0000': 0x4DA0310D}

# V1HOOKS, the start hook (id 2): the OS start-up's routine called after its main loop's
# setjmp (r4 = the setjmp value), the literal word holding it, every mov.l that loads that
# word (02.00 shares it with the error-recovery setjmp function), the start byte the OS
# stores in each call's delay slot, the key event poster (GetKey's), and FNV-1a of the
# first START_LEN bytes of the routine and the poster's POST_LEN bytes.
START_LEN, POST_LEN = 0x60, 0x12
START = {
    '02.00.0000': (0x803407D0, 0x8033F038, (0x8033EF7C, 0x8033EFA8), 0x8C0AFE24, 0x801D2AFE),
    '02.20.0000': (0x803A5840, 0x803A400C, (0x803A3F70,), 0x8C0B1304, 0x8022D5E6),
}
START_FNV = {'02.00.0000': 0xE0774403, '02.20.0000': 0x9DE7EA7B}
POST_FNV = {'02.00.0000': 0x277D773B, '02.20.0000': 0x277D773B}     # the same bytes in both
POST_TARGET = {'02.00.0000': 0x80238C74, '02.20.0000': 0x8029C938}   # where the poster jumps


def start_site_problems(d, ver):
    """Why the start hook's word is not the proven one, or []."""
    start, site, pcs, flag, post = START[ver]
    out = []
    o = site - 0x80000000
    if struct.unpack('>I', d[o:o + 4])[0] != start:
        return ['start word at 0x%X does not hold 0x%X' % (site, start)]
    loads = literal_loads(d, site)
    if sorted(p for p, _ in loads) != sorted(pcs):
        out.append('start word at 0x%X is loaded at %s, not %s' %
                   (site, ['0x%X' % p for p, _ in loads], ['0x%X' % p for p in pcs]))
    for pc, rn in loads:
        p = pc - 0x80000000
        for q in range(p + 2, p + 18, 2):
            op = (d[q] << 8) | d[q + 1]
            if op == 0x400B | (rn << 8):
                slot = (d[q + 2] << 8) | d[q + 3]
                if slot & 0xF00F != 0x2000:      # mov.b Rm,@Rn: the start byte
                    out.append('call at 0x%X: no byte store in its delay slot' % (q + 0x80000000))
                break
            if (op >> 12) in (0xD, 0xE, 0x6) and (op >> 8) & 0xF == rn:
                out.append('no jsr of the word loaded at 0x%X' % pc)
                break
        else:
            out.append('no jsr of the word loaded at 0x%X' % pc)
    so, po = start - 0x80000000, post - 0x80000000
    if fnv1a(d[so:so + START_LEN]) != START_FNV[ver]:
        out.append('start routine 0x%X is not the proven one (0x%08X)' % (start, fnv1a(d[so:so + START_LEN])))
    if fnv1a(d[po:po + POST_LEN]) != POST_FNV[ver]:
        out.append('event poster 0x%X is not the proven one (0x%08X)' % (post, fnv1a(d[po:po + POST_LEN])))
    lit = ((po + 6) & ~3) + 4 + d[po + 7] * 4          # its mov.l @(disp,pc),r2 (d2 48)
    if struct.unpack('>I', d[lit:lit + 4])[0] != POST_TARGET[ver]:
        out.append('event poster 0x%X does not jump to 0x%X' % (post, POST_TARGET[ver]))
    return out


def literal_loads(d, word_addr):
    """Every mov.l @(disp,pc) in the image that loads the word at word_addr, as
    (pc, register)."""
    o = word_addr - 0x80000000
    out = []
    for disp in range(256):
        pc = o - 4 - disp * 4
        for p in (pc, pc + 2):
            if p < 0x20000:
                continue
            op = (d[p] << 8) | d[p + 1]
            if op >> 12 == 0xD and op & 0xFF == disp and (p & ~3) + 4 + disp * 4 == o:
                out.append((p + 0x80000000, (op >> 8) & 0xF))
    return out


def site_problems(d, site, target):
    """Why the literal word at site is not a PowerOff(1) call's and only that, or []."""
    o = site - 0x80000000
    if struct.unpack('>I', d[o:o + 4])[0] != target:
        return ['word at 0x%X does not hold PowerOff 0x%X' % (site, target)]
    loads = literal_loads(d, site)
    if len(loads) != 1:
        return ['word at 0x%X is loaded %d times, not once' % (site, len(loads))]
    pc, rn = loads[0]
    p = pc - 0x80000000
    # within the next 8 instructions: jsr @rn with mov #1,r4 in its delay slot, and
    # rn not written in between
    for q in range(p + 2, p + 18, 2):
        op = (d[q] << 8) | d[q + 1]
        if op == 0x400B | (rn << 8):
            if (d[q + 2] << 8) | d[q + 3] == 0xE401:
                return []
            return ['call at 0x%X does not pass r4 = 1' % (q + 0x80000000)]
        if (op >> 12) in (0xD, 0xE, 0x6) and (op >> 8) & 0xF == rn:
            break
    return ['no jsr of the word loaded at 0x%X' % pc]


def hooks_problems(hooks, ver, poweroff, sites, start=None):
    """Why the hooks blob's table is not layout 1 for this version, or []."""
    out = []
    if hooks[:4] != b'CUHK':
        return ['hooks table has no CUHK magic']
    layout, slots, os_tag = struct.unpack('>HHI', hooks[4:12])
    if (layout, slots) != (HOOKS_LAYOUT, HOOKS_SLOTS):
        out.append('hooks table layout %d / %d slots' % (layout, slots))
    if os_tag != int(ver[0:2] + ver[3:5], 16):
        out.append('hooks table OS tag 0x%X' % os_tag)
    used = []
    for i in range(slots):
        sid, flags, site, stock, entry = struct.unpack('>HHIII', hooks[16 + i * 16:32 + i * 16])
        if sid == 0xFFFF:
            if hooks[16 + i * 16:32 + i * 16] != b'\xff' * 16:
                out.append('free slot %d is not erased' % i)
            continue
        used.append((sid, flags, site, stock, entry))
        if not HOOKS_OFF + 0x80 <= (entry & 0x1FFFFFFF) < HOOKS_OFF + len(hooks) or \
                entry >> 29 != 5 or entry & 1:
            out.append('slot %d entry 0x%X is not in the hooks code' % (i, entry))
    want = [(1, 0, sites[0], poweroff), (1, 1, sites[1], poweroff)]
    if start:
        want.append((2, 0, start[1], start[0]))     # V1HOOKS: slot 2, the start hook
    if [u[:4] for u in used] != want:
        out.append('hooks table slots are not the power-off pair and the start hook')
    return out, used


def checksum(d, k):
    return (sum(d[0x20000:0xB20000]) + sum(d[0xB5FEF0:CSUM_OFF]) + k) & 0xFFFFFFFF


def hook_bytes():
    # mov.l @(4,pc),r2 ; jmp @r2 ; nop (delay slot) ; nop (pad) ; .long 0xA0B00000
    # The hook offsets are 4-aligned, so the literal sits at hook + 8.
    return bytes.fromhex('D201 422B 0009 0009'.replace(' ', '')) + \
        struct.pack('>I', 0xA0000000 + BLOB_OFF)


def die(msg):
    sys.exit('make-os: ' + msg)


def main():
    if len(sys.argv) != 3:
        die('usage: make-os.py STOCK OUT')
    d = bytearray(open(sys.argv[1], 'rb').read())
    if len(d) < 0xB60000:
        die('image too small')
    ver = d[0x20020:0x2002A].decode('ascii', 'replace')
    if ver not in VERSIONS:
        die('unsupported OS version %r (need 02.00.0000 or 02.20.0000)' % ver)
    hook, k, exam = VERSIONS[ver]
    if d[hook:hook + 12] != STOCK_HOOK:
        die('hook site at 0x%X does not hold the stock bytes' % hook)
    if any(b != 0xFF for b in d[BLOB_OFF:BLOB_OFF + BLOB_MAX]):
        die('blob area 0x%X-0x%X is not empty' % (BLOB_OFF, BLOB_OFF + BLOB_MAX - 1))
    for p in exam_code_problems(d, exam):
        die(p)
    stored = struct.unpack('>I', d[CSUM_OFF:CSUM_OFF + 4])[0]
    if checksum(d, k) != stored:
        die('checksum formula does not reproduce the stock value 0x%08X' % stored)

    here = os.path.dirname(os.path.abspath(__file__))
    blob_path = os.path.join(here, '..', 'build', 'blob-%s.bin' % ver[:5])
    blob = open(blob_path, 'rb').read()
    if not 0 < len(blob) <= BLOB_MAX:
        die('blob is %d bytes (max %d)' % (len(blob), BLOB_MAX))

    poweroff, plen, site_key, site_auto = POWEROFF[ver]
    po = poweroff - 0x80000000
    if fnv1a(d[po:po + plen]) != POWEROFF_FNV[ver]:
        die('PowerOff at 0x%X is not the proven one' % poweroff)
    for site in (site_key, site_auto):
        for p in site_problems(d, site, poweroff):
            die(p)
    if any(b != 0xFF for b in d[HOOKS_OFF:HOOKS_OFF + HOOKS_MAX]):
        die('hooks area 0x%X-0x%X is not empty' % (HOOKS_OFF, HOOKS_OFF + HOOKS_MAX - 1))
    hooks = open(os.path.join(here, '..', 'build', 'hooks-%s.bin' % ver[:5]), 'rb').read()
    if not 0 < len(hooks) <= HOOKS_MAX:
        die('hooks are %d bytes (max %d)' % (len(hooks), HOOKS_MAX))
    for p in start_site_problems(d, ver):
        die(p)
    probs, used = hooks_problems(hooks, ver, poweroff, (site_key, site_auto), START[ver])
    for p in probs:
        die(p)

    stock = bytes(d)
    d[hook:hook + 12] = hook_bytes()
    d[BLOB_OFF:BLOB_OFF + len(blob)] = blob
    d[HOOKS_OFF:HOOKS_OFF + len(hooks)] = hooks
    for sid, flags, site, old, entry in used:
        d[site - 0x80000000:site - 0x80000000 + 4] = struct.pack('>I', entry)
    new = checksum(d, k)
    d[CSUM_OFF:CSUM_OFF + 4] = struct.pack('>I', new)

    # Prove the output differs from stock only in the allowed places: the TOOLS hook,
    # the blob, the hooks area, the hooked literal words and the checksum.
    allowed = [(hook, hook + 12), (BLOB_OFF, BLOB_OFF + BLOB_MAX), (CSUM_OFF, CSUM_OFF + 4),
               (HOOKS_OFF, HOOKS_OFF + HOOKS_MAX)] + \
        [(u[2] - 0x80000000, u[2] - 0x80000000 + 4) for u in used]
    for i, (a, b) in enumerate(zip(stock, d)):
        if a != b and not any(lo <= i < hi for lo, hi in allowed):
            die('unexpected change at 0x%X' % i)
    if checksum(d, k) != struct.unpack('>I', d[CSUM_OFF:CSUM_OFF + 4])[0]:
        die('output checksum does not verify')

    open(sys.argv[2], 'wb').write(d)
    print('make-os: %s -> %s: OS %s, hook at 0x%X, blob %d bytes at 0x%X, '
          'hooks %d bytes at 0x%X (%s), Exam Mode check 0x%X, checksum 0x%08X -> 0x%08X' %
          (sys.argv[1], sys.argv[2], ver, hook, len(blob), BLOB_OFF, len(hooks), HOOKS_OFF,
           ', '.join('0x%X -> 0x%X' % (u[2], u[4]) for u in used), exam, stored, new))


if __name__ == '__main__':
    main()
