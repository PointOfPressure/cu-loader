#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
# Casio Unlocked - OS hook checks (run from the repo root after build.sh). The patched
# images' own bytes run in tests/sh4.py, with Python stand-ins for the OS routines the
# hooks call (PowerOff, BFile, the SPU RAM's init and alloc; IsExamMode is trapped so
# asking it at all is caught):
#  table  the hook table at 0xB01000 is layout 1 and names the two power-off words;
#         each word, loaded by its one mov.l in the OS, reaches the hook with r4 = 1
#  stock  every way to the stock off: r4 != 1, a cable, no file, and each
#         kind of bad file. PowerOff gets r4 = 1 (or the r4 given), r8-r15 and pr as
#         the OS called with, the VRAM exactly as it was, every file opened closed
#  hook   a good file, in Exam Mode too: the payload is read into the VRAM's memory and called with the
#         context and every interrupt masked (SR as it was again at PowerOff); the VRAM comes back byte for byte; action 0 = PowerOff(0) with the
#         backlight's applied level set to the user's, any other = PowerOff(1); a real
#         SH-4 payload runs too
#  writes nothing is written outside the off message's own scratch, the stack below
#         the caller's and the backlight's applied level byte
#  start  V1HOOKS: slot 2, the start hook (id 2): the OS's start-up routine is called as
#         the OS called it and its r0 returned; the event 0x75F7 is posted once, after
#         it, only for setjmp value 0 + start byte 0, on batteries (in Exam Mode too), with
#         a good CUHOOKS.BIN that has id 2; every other way nothing (no post, files closed,
#         no file opened at all for the cheap refusals); the OS's own call sites (both
#         loads of the shared word in 02.00) reach it with the start byte they store
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sh4 import Cpu, Stop, record, put_log, EXAM_ON, EXAM_OFF  # noqa

VERSIONS = [
    # name, patched, PowerOff, sites (key, auto), IsExamMode, Open, Close, Read,
    # SPU init, SPU alloc, backlight applied, user
    ('02.20', 'build/os-2.20-cu-876.bin', 0x80306F50, (0x8022D444, 0x8029C7F0), 0x80308A8C,
     0x803985FC, 0x8039877A, 0x80398AEE, 0x8029A0B6, 0x8029A1C6, 0x8C0B11B8, 0x8C0B11B9),
    ('02.00', 'build/os-2.00-cu-875.bin', 0x802A2428, (0x801D295C, 0x80238B2C), 0x802A3F40,
     0x803338D0, 0x80333A4E, 0x80333DC2, 0x802363FA, 0x8023650A, 0x8C0AFCD8, 0x8C0AFCD9),
]
# V1HOOKS, the start hook: start-up routine, its word, the OS's loads of it with the start
# byte each stores (0 the start-up, 1 the error recovery), the start byte, the poster
START = {
    '02.20': (0x803A5840, 0x803A400C, ((0x803A3F70, 0),), 0x8C0B1304, 0x8022D5E6),
    '02.00': (0x803407D0, 0x8033F038, ((0x8033EF7C, 0), (0x8033EFA8, 1)), 0x8C0AFE24, 0x801D2AFE),
}
EVENT = 0x75F7
HOOKS = 0xB01000
VRAM, VRAM_LEN = 0xAC000000, 0x28800
SPU_BLOCK = 0xFE200010          # what the alloc stand-in returns
SCRATCH = [(0xFE200000, 0x200000), (0xE5007000, 0x2000), (0xE5017000, 0x2000),
           (0xE5200000, 0x1000)]
PORT = 0xA4050162
SP = 0x8C0F0000
FILE = '\\\\fls0\\CUHOOKS.BIN'

fails = 0


def check(ok, what):
    global fails
    if not ok:
        fails += 1
        print('  wrong: ' + what)
    return ok


def fnv1a(b):
    h = 0x811C9DC5
    for x in b:
        h = ((h ^ x) * 0x01000193) & 0xFFFFFFFF
    return h


def hook_file(payload, entry_off=0, link=0x8C000000, hid=1, sum_=None, magic=b'CUHF',
              layout=1, n=None, extra=()):
    """A CUHOOKS.BIN with one power-off payload (and extra (id, payload) entries first)."""
    ents = list(extra) + [(hid, payload, entry_off, link, sum_)]
    count = len(ents) if n is None else n
    head = magic + struct.pack('>HHII', layout, count, 0, 0)
    off = 16 + 32 * len(ents)
    body, tab = b'', b''
    for e in ents:
        if len(e) == 2:
            e = (e[0], e[1], 0, 0x8C000000, None)
        i, p, eo, lk, sm = e
        tab += struct.pack('>HHIIIII8x', i, 0, off + len(body), len(p), lk, lk + eo,
                           fnv1a(p) if sm is None else sm)
        body += p
        while len(body) % 4:
            body += b'\0'
    return head + tab + body


class Run:
    """One call of a hook entry, with the OS stood in for."""

    def __init__(self, v, img, r4=1, cable=False, exam=False, files=None, user=3,
                 applied=1, action=0, site=0, real=False, short_payload=False):
        (self.name, _, self.poweroff, self.sites, self.exam, self.open, self.close,
         self.read, self.spuinit, self.spualloc, self.lv_applied, self.lv_user) = v
        cpu = self.cpu = Cpu(put_log(img, [record(EXAM_ON if exam else EXAM_OFF)]))
        cpu.max_steps = 10_000_000
        for base, size in SCRATCH:
            cpu.map(base, size)
        port = cpu.map(PORT & ~1, 2)
        port[PORT & 1] = 0x02 if cable else 0x00
        self.files = files or {}
        self.fds = {}
        self.calls = []
        self.payload_seen = None
        self.ctx = None
        self.action = action
        rng = random.Random(1)
        self.vram0 = bytes(rng.getrandbits(8) for _ in range(VRAM_LEN))
        cpu.put(VRAM, self.vram0)
        cpu.put(self.lv_applied, bytes([applied]))
        cpu.put(self.lv_user, bytes([user]))
        self.short_payload = short_payload
        cpu.traps.update({self.poweroff: self.t_poweroff, self.exam: self.t_exam,
                          self.open: self.t_open, self.close: self.t_close,
                          self.read: self.t_read, self.spuinit: self.t_spuinit,
                          self.spualloc: self.t_spualloc})
        self.real = real
        table = cpu.get(0xA0000000 + HOOKS, 16 + 16 * 16)
        self.entry = struct.unpack('>I', table[16 + 16 * site + 12:16 + 16 * site + 16])[0]
        for i in range(16):
            cpu.r[i] = rng.getrandbits(32)
        cpu.r[4] = r4
        cpu.r[15] = SP
        cpu.pr = 0x8CF00000
        cpu.sr = 0x40000000                     # privileged, interrupts on (IMASK 0)
        self.regs0 = list(cpu.r)
        self.pr0 = cpu.pr
        cpu.stops.add(0x8CF00000)
        cpu.writes = []
        self.off = None

    # OS stand-ins
    def t_poweroff(self, c):
        self.off = dict(r4=c.r[4], regs=list(c.r), pr=c.pr, sr=c.sr, vram=c.get(VRAM, VRAM_LEN),
                        applied=c.get(self.lv_applied, 1)[0], user=c.get(self.lv_user, 1)[0])
        self.calls.append(('poweroff', c.r[4]))
        c.stops.add(c.pr)                         # the run ends where PowerOff returns

    def t_exam(self, c):
        self.calls.append(('exam',)); c.r[0] = 1 if self.cpu.flash_exam else 0

    def t_open(self, c):
        name = ''
        for i in range(64):
            u = int.from_bytes(c.get(c.r[4] + 2 * i, 2), 'big')
            if not u:
                break
            name += chr(u)
        self.calls.append(('open', name, c.r[5]))
        if name in self.files and c.r[5] == 1:
            fd = 0x10 + len(self.fds)
            self.fds[fd] = True
            c.r[0] = fd
        else:
            c.r[0] = (-1) & 0xFFFFFFFF

    def t_read(self, c):
        fd, buf, n, pos = c.r[4], c.r[5], c.r[6], c.r[7]
        self.calls.append(('read', fd, buf, n, pos))
        if not self.fds.get(fd):
            c.r[0] = (-5) & 0xFFFFFFFF; return
        data = self.files[FILE][pos:pos + n]
        if self.short_payload and pos > 0:
            data = data[:-1]
        c.put(buf, data)
        c.r[0] = len(data)

    def t_close(self, c):
        self.calls.append(('close', c.r[4]))
        if self.fds.get(c.r[4]):
            self.fds[c.r[4]] = False
            c.r[0] = 0
        else:
            c.r[0] = (-1) & 0xFFFFFFFF

    def t_spuinit(self, c):
        self.calls.append(('spuinit', c.r[4]))
        for base, size in ((0xFE200000, 0x28000), (0xFE240000, 0x2A000), (0xFE280000, 0xC000)):
            c.put(base, bytes(size))

    def t_spualloc(self, c):
        self.calls.append(('spualloc', c.r[4])); c.r[0] = SPU_BLOCK

    def t_payload(self, c):
        self.calls.append(('payload',))
        self.payload_imask = (c.sr >> 4) & 15
        ctx = c.get(c.r[4], 32)
        self.ctx = struct.unpack('>IHHIIIIII', ctx)
        self.payload_seen = c.get(0x8C000000, self.ctx[8])
        # the payload draws: it may overwrite its whole area and the scratch after it
        c.put(0x8C000000, bytes([0x5A]) * VRAM_LEN)
        c.r[0] = self.action
        for i in range(1, 8):
            c.r[i] = 0xDEAD0000 + i

    def go(self, payload_entry=None):
        if payload_entry is not None and not self.real:
            self.cpu.traps[payload_entry] = self.t_payload
        self.cpu.run(self.entry)
        return self


def problems(run, want_r4):
    """What is wrong with how the run reached PowerOff."""
    out = []
    o = run.off
    if o is None:
        return ['PowerOff was not reached']
    if o['r4'] != want_r4:
        out.append('PowerOff(%d), want %d' % (o['r4'], want_r4))
    if [x for x in run.calls if x[0] == 'poweroff'] != [('poweroff', want_r4)]:
        out.append('PowerOff called %s' % [x for x in run.calls if x[0] == 'poweroff'])
    if o['sr'] != 0x40000000:
        out.append('SR 0x%X at PowerOff' % o['sr'])
    if o['pr'] != run.pr0:
        out.append('pr 0x%X, want 0x%X' % (o['pr'], run.pr0))
    for i in range(8, 16):
        if o['regs'][i] != run.regs0[i]:
            out.append('r%d changed' % i)
    if o['vram'] != run.vram0:
        out.append('VRAM not as it was')
    if any(run.fds.values()):
        out.append('a file left open')
    if ('exam',) in run.calls:
        out.append('the hook asked IsExamMode')
    for a, n in run.cpu.writes:
        ok = (SP - 0x400 <= a and a + n <= SP) or \
            (0x8C000000 <= a and a + n <= 0x8C000000 + VRAM_LEN) or \
            (VRAM <= a and a + n <= VRAM + VRAM_LEN) or \
            any(b <= a and a + n <= b + s for b, s in SCRATCH) or \
            a == run.lv_applied
        if not ok:
            out.append('write at 0x%08X' % a)
            break
    return out


class StartRun:
    """One call of the start hook's entry, with the OS stood in for."""

    def __init__(self, v, img, value=0, flag=0, cable=False, exam=False, files=None):
        (self.name, _, _, _, self.exam, self.open, self.close, self.read) = v[:8]
        self.start, self.site, self.loads, self.flag, self.post = START[self.name]
        cpu = self.cpu = Cpu(put_log(img, [record(EXAM_ON if exam else EXAM_OFF)]))
        cpu.max_steps = 1_000_000
        port = cpu.map(PORT & ~1, 2)
        port[PORT & 1] = 0x02 if cable else 0x00
        self.files = files or {}
        self.fds = {}
        self.calls = []
        self.exam_on = exam
        cpu.put(self.flag, bytes([flag]))
        cpu.traps.update({self.start: self.t_start, self.exam: self.t_exam, self.open: self.t_open,
                          self.close: self.t_close, self.read: self.t_read, self.post: self.t_post})
        table = cpu.get(0xA0000000 + HOOKS, 16 + 16 * 16)
        self.entry = struct.unpack('>I', table[16 + 16 * 2 + 12:16 + 16 * 2 + 16])[0]
        rng = random.Random(value * 7 + flag)
        for i in range(16):
            cpu.r[i] = rng.getrandbits(32)
        cpu.r[4] = value
        cpu.r[15] = SP
        cpu.pr = 0x8CF00000
        cpu.sr = 0x40000000
        self.regs0 = list(cpu.r)
        cpu.stops.add(0x8CF00000)
        cpu.writes = []

    def t_start(self, c):
        self.calls.append(('start', tuple(c.r[4:8]) == tuple(self.regs0[4:8]),
                           tuple(c.r[8:15]) == tuple(self.regs0[8:15])))
        c.r[0] = 0x5A5A1234

    def t_exam(self, c):
        self.calls.append(('exam',)); c.r[0] = 1 if self.exam_on else 0

    def t_open(self, c):
        name = ''
        for i in range(64):
            u = int.from_bytes(c.get(c.r[4] + 2 * i, 2), 'big')
            if not u:
                break
            name += chr(u)
        self.calls.append(('open', name, c.r[5]))
        if name in self.files and c.r[5] == 1:
            fd = 0x10 + len(self.fds)
            self.fds[fd] = True
            c.r[0] = fd
        else:
            c.r[0] = (-1) & 0xFFFFFFFF

    def t_read(self, c):
        fd, buf, n, pos = c.r[4], c.r[5], c.r[6], c.r[7]
        self.calls.append(('read', n, pos))
        if not self.fds.get(fd):
            c.r[0] = (-5) & 0xFFFFFFFF; return
        data = self.files[FILE][pos:pos + n]
        c.put(buf, data)
        c.r[0] = len(data)

    def t_close(self, c):
        self.calls.append(('close',))
        self.fds[c.r[4]] = False
        c.r[0] = 0

    def t_post(self, c):
        self.calls.append(('post', c.r[4], c.r[5]))
        c.r[0] = 0

    def go(self):
        self.cpu.run(self.entry)
        c = self.cpu
        out = []
        if c.pc != 0x8CF00000:
            out.append('did not return to the caller')
        if c.r[0] != 0x5A5A1234:
            out.append("r0 0x%X, not the routine's" % c.r[0])
        for i in range(8, 16):
            if c.r[i] != self.regs0[i]:
                out.append('r%d changed' % i)
        starts = [x for x in self.calls if x[0] == 'start']
        if len(starts) != 1 or not starts[0][1]:
            out.append('the routine was not called once with r4-r7 as given')
        if self.calls[:1] != starts[:1]:
            out.append('something ran before the routine')
        if any(self.fds.values()):
            out.append('a file left open')
        if any(x[0] == 'exam' for x in self.calls):
            out.append('the start hook asked IsExamMode')
        for a, n in c.writes:
            if not (SP - 0x400 <= a and a + n <= SP):
                out.append('write at 0x%08X' % a)
                break
        return out


def start_file(ids, magic=b'CUHF', layout=1, n=None, cut=None):
    """A CUHOOKS.BIN with entries of these ids (no payloads)."""
    head = magic + struct.pack('>HHII', layout, len(ids) if n is None else n, 0, 0)
    for i in ids:
        head += struct.pack('>HHIIIII8x', i, 0, 0, 0, 0, 0, 0x811C9DC5)
    return head[:cut] if cut else head


def start_checks(v, img):
    name = v[0]
    st = START[name]
    total = 0
    good = start_file([2])
    cases = [
        # label, kwargs, file, posted, file opened
        ('start, file with id 2', dict(), good, True, True),
        ('start, power-off and start entries', dict(), start_file([1, 2]), True, True),
        ('start, id 2 last of 8', dict(), start_file([9, 9, 9, 9, 9, 9, 1, 2]), True, True),
        ('longjmp back (1)', dict(value=1), good, False, False),
        ('HOME from an app (2)', dict(value=2), good, False, False),
        ('error recovery\'s call (byte 1)', dict(flag=1), good, False, False),
        ('cable', dict(cable=True), good, False, False),
        ('Exam Mode', dict(exam=True), good, True, True),
        ('no file', dict(), None, False, True),
        ('bad file: magic', dict(), start_file([2], magic=b'CUHG'), False, True),
        ('bad file: layout 2', dict(), start_file([2], layout=2), False, True),
        ('bad file: n 0', dict(), start_file([2], n=0), False, True),
        ('bad file: n 9', dict(), start_file([2], n=9), False, True),
        ('bad file: short', dict(), start_file([2], cut=40), False, True),
        ('bad file: no id 2 (power-off only)', dict(), start_file([1]), False, True),
    ]
    for lab, kw, f, posted, opened in cases:
        run = StartRun(v, img, files={FILE: f} if f is not None else {}, **kw)
        try:
            p = run.go()
        except Stop as e:
            p = ['stopped: %s' % e]
        posts = [x for x in run.calls if x[0] == 'post']
        if posted and posts != [('post', EVENT, 0)]:
            p.append('posts %s, want one of 0x%X' % (posts, EVENT))
        if posted and run.calls[-1][0] != 'post':
            p.append('the post is not last: %s' % [x[0] for x in run.calls])
        if not posted and posts:
            p.append('posted %s' % posts)
        if any(x[0] == 'open' for x in run.calls) != opened:
            p.append('file %sopened' % ('not ' if opened else ''))
        check(not p, '%s start %s: %s' % (name, lab, '; '.join(p)))
        total += 1
        print('start %s %s: routine called as the OS called it, its r0 back, r8-r15 kept, %s; calls %s' %
              (name, lab, 'event 0x%X posted' % EVENT if posted else 'nothing posted',
               ' '.join(x[0] for x in run.calls)))
    # the OS's own call sites: each mov.l of the word, the instructions before it that set
    # the start byte's address and value, then its jsr: the hook entry with that byte
    entry = struct.unpack('>I', img[st[1] - 0x80000000:st[1] - 0x7FFFFFFC])[0]
    for pc, byte in st[2]:
        cpu = Cpu(img)
        cpu.put(st[3], b'\x5a')
        p = pc - 0x80000000
        # the delay slot's mov.b Rm,@Rn: find Rn's literal (the start byte) and Rm's mov #imm
        jq = next(q for q in range(p + 2, p + 18, 2)
                  if (img[q] << 8 | img[q + 1]) & 0xF0FF == 0x400B)
        slot = img[jq + 2] << 8 | img[jq + 3]
        rn, rm = (slot >> 8) & 15, (slot >> 4) & 15
        setters = {}
        for q in range(p - 16, p, 2):
            op = img[q] << 8 | img[q + 1]
            if op >> 12 == 0xD and (op >> 8) & 15 == rn:
                a = (q & ~3) + 4 + (op & 0xFF) * 4
                setters['n'] = struct.unpack('>I', img[a:a + 4])[0]
            if op >> 12 == 0xE and (op >> 8) & 15 == rm:
                setters['m'] = op & 0xFF
        ok = setters.get('n') == st[3] and setters.get('m') == byte
        cpu.r[rn], cpu.r[rm] = st[3], byte
        cpu.r[15] = SP
        cpu.stops.add(entry)
        q = pc
        while q not in cpu.stops:
            q = cpu.exec(q, False)
            if q == jq + 4 or q == entry:
                break
        got = cpu.get(st[3], 1)[0]
        check(ok and q == entry and got == byte,
              '%s start site 0x%X: reached 0x%X, byte %d (setters %s)' % (name, pc, q, got, setters))
        total += 1
        print('site %s 0x%X: the OS stores %d to the start byte 0x%X in the delay slot and its jsr '
              'reaches the start hook 0x%X' % (name, pc, byte, st[3], entry))
    return total


def main():
    total = 0
    for v in VERSIONS:
        name, path, poweroff, sites = v[0], v[1], v[2], v[3]
        img = open(path, 'rb').read()
        # table
        t = img[HOOKS:HOOKS + 16 + 256]
        magic, layout, slots, os_tag, name_off = struct.unpack('>4sHHII', t[:16])
        check(magic == b'CUHK' and layout == 1 and slots == 16, name + ' table header')
        check(os_tag == int(name[:2] + name[3:], 16), name + ' table OS tag')
        nm = img[HOOKS + name_off:HOOKS + name_off + 40]
        check(nm.decode('utf-16-be').split('\0')[0] == FILE, name + ' file name in the table')
        used = [struct.unpack('>HHIII', t[16 + 16 * i:32 + 16 * i]) for i in range(16)]
        check([u[:4] for u in used[:2]] == [(1, 0, sites[0], poweroff), (1, 1, sites[1], poweroff)],
              name + ' slots 0 and 1')
        st = START[name]
        check(used[2][:5] == (2, 0, st[1], st[0], used[2][4]) and
              struct.unpack('>I', img[st[1] - 0x80000000:st[1] - 0x7FFFFFFC])[0] == used[2][4],
              name + ' slot 2 (start)')
        check(all(t[16 + 16 * i:32 + 16 * i] == b'\xff' * 16 for i in range(3, 16)),
              name + ' slots 3-15 free')
        for i, site in enumerate(sites):
            check(struct.unpack('>I', img[site - 0x80000000:site - 0x7FFFFFFC])[0] == used[i][4],
                  name + ' site 0x%X holds the hook' % site)
        print('table %s: CUHK layout 1, 16 slots, OS 0x%04X, %s; power-off at 0x%X (SHIFT AC) '
              '-> 0x%X, 0x%X (Auto Power Off) -> 0x%X; start at 0x%X -> 0x%X; 13 slots free' %
              (name, os_tag, FILE, sites[0], used[0][4], sites[1], used[1][4], st[1], used[2][4]))

        good = bytes(random.Random(7).getrandbits(8) for _ in range(30000)) + b'\0\x09\0\x09'
        cases = []
        # (label, kwargs, file or None, want r4, payload called)
        cases.append(('r4 = 0', dict(r4=0), hook_file(good), 0, False))
        cases.append(('r4 = 2', dict(r4=2), hook_file(good), 2, False))
        cases.append(('cable', dict(cable=True), hook_file(good), 1, False))
        cases.append(('no file', dict(), None, 1, False))
        bad = [
            ('magic', hook_file(good, magic=b'CUHG')),
            ('layout 2', hook_file(good, layout=2)),
            ('n 0', hook_file(good, n=0)),
            ('n 9', hook_file(good, n=9)),
            ('short header', hook_file(good)[:40]),
            ('no power-off entry', hook_file(good, hid=2)),
            ('link', hook_file(good, link=0x8C010000)),
            ('size 0', hook_file(b'')),
            ('size too big', hook_file(bytes(0x28804))),
            ('entry past the end', hook_file(good, entry_off=len(good))),
            ('entry odd', hook_file(good, entry_off=3)),
            ('sum', hook_file(good, sum_=fnv1a(good) ^ 1)),
        ]
        for lab, f in bad:
            cases.append(('bad file: ' + lab, dict(), f, 1, False))
        cases.append(('bad file: payload short read', dict(short_payload=True), hook_file(good), 1, False))
        for lab, kw, f, want, called in cases:
            files = {FILE: f} if f is not None else {}
            run = Run(v, img, files=files, **kw)
            run.cpu.flash_exam = kw.get('exam', False)
            try:
                run.go(0x8C000000)
                p = problems(run, want)
            except Stop as e:
                p = ['stopped: %s' % e]
            if 'payload' in [c[0] for c in run.calls]:
                p.append('payload called')
            if kw.get('cable') or kw.get('exam') or kw.get('r4', 1) != 1:
                if any(c[0] == 'open' for c in run.calls):
                    p.append('file opened')
            check(not p, '%s %s: %s' % (name, lab, '; '.join(p)))
            total += 1
            print('stock %s %s: PowerOff(%d), r8-r15 and pr kept, VRAM as it was, calls %s' %
                  (name, lab, want, ' '.join(c[0] for c in run.calls if c[0] != 'poweroff')
                   or 'none'))

        # the hook proper
        for site in (0, 1):
            for action, user, applied in ((0, 3, 1), (0, 5, 0), (0, 0, 2), (1, 3, 1), (7, 3, 1)):
                f = hook_file(good, entry_off=0x40, extra=[(9, b'other entry first')])
                run = Run(v, img, files={FILE: f}, action=action, user=user, applied=applied,
                          site=site)
                run.cpu.flash_exam = False
                try:
                    run.go(0x8C000040)
                    want = 0 if action == 0 else 1
                    p = problems(run, want)
                except Stop as e:
                    p = ['stopped: %s' % e]
                if run.ctx is None:
                    p.append('payload not called')
                else:
                    want_ctx = (32, 1, 1, site, int(name[:2] + name[3:], 16), 1, 0x8C000000,
                                0x8C000000 + VRAM_LEN, len(good))
                    if run.ctx != want_ctx:
                        p.append('context %s, want %s' % (run.ctx, want_ctx))
                    if run.payload_seen != good:
                        p.append('payload bytes not at 0x8C000000')
                    if run.payload_imask != 15:
                        p.append('payload ran with IMASK %d' % run.payload_imask)
                if run.off:
                    wa = user if action == 0 and 1 <= user <= 5 else applied
                    if run.off['applied'] != wa or run.off['user'] != user:
                        p.append('backlight applied %d user %d, want %d %d' %
                                 (run.off['applied'], run.off['user'], wa, user))
                seq = [c[0] for c in run.calls]
                want_seq = ['open', 'read', 'spuinit', 'spualloc', 'read', 'close',
                            'payload', 'poweroff']    # (closed before the payload runs)
                if seq != want_seq:
                    p.append('calls %s' % seq)
                check(not p, '%s hook site %d action %d: %s' % (name, site, action, '; '.join(p)))
                total += 1
                print('hook %s site %d action %d user %d applied %d: payload read to 0x8C000000 '
                      'and called with interrupts masked (context ok), VRAM back byte for byte, PowerOff(%d), '
                      'applied level %d' % (name, site, action, user, applied,
                                            run.off['r4'] if run.off else -1,
                                            run.off['applied'] if run.off else -1))

        # a real SH-4 payload: r0 = 0 if r4 points at a context of 32 bytes, else 1
        code = bytes.fromhex('6042' '8820' '8902' 'E001' '000B' '0009' '000B' 'E000')
        # mov.l @r4,r0; cmp/eq #32,r0; bt +2; mov #1,r0; rts; nop; rts; mov #0,r0
        run = Run(v, img, files={FILE: hook_file(code)}, real=True)
        run.cpu.flash_exam = False
        try:
            run.go()
            p = problems(run, 0)
        except Stop as e:
            p = ['stopped: %s' % e]
        check(not p, '%s real payload: %s' % (name, '; '.join(p)))
        total += 1
        print('real %s: an SH-4 payload run from 0x8C000000 read its context and chose '
              'PowerOff(0)' % name)

        # from the OS's own call sites: the mov.l that loads each word, then its jsr
        for i, site in enumerate(sites):
            o = site - 0x80000000
            pc = None
            for disp in range(256):
                for q in (o - 4 - disp * 4, o - 2 - disp * 4):
                    op = (img[q] << 8) | img[q + 1]
                    if op >> 12 == 0xD and op & 0xFF == disp and (q & ~3) + 4 + disp * 4 == o:
                        pc = q + 0x80000000
            cpu = Cpu(img)
            entry = struct.unpack('>I', img[site - 0x80000000:site - 0x7FFFFFFC])[0]
            cpu.stops.add(entry)
            rn = (img[pc - 0x80000000] & 0x0F)
            cpu.r[15] = SP
            seen = None
            q = pc
            while q not in cpu.stops:          # step the site's own instructions
                op = cpu.rd(q, 2)
                if op == 0x400B | (rn << 8):   # its jsr
                    q = cpu.exec(q, False)
                    seen = (q, cpu.r[4])
                    break
                q = cpu.exec(q, False)
            check(seen == (entry, 1), '%s site 0x%X: reached %s' % (name, site, seen))
            total += 1
            print('site %s 0x%X: the OS\'s mov.l at 0x%X and its jsr reach the hook 0x%X '
                  'with r4 = 1' % (name, site, pc, entry))
        total += start_checks(v, img)
    print('%d runs, %s' % (total, 'all as expected' if not fails else '%d wrong' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
