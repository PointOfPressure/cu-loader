#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
# Casio Unlocked - a small SH-4A interpreter (integer instructions, big-endian) for host
# tests: it runs the hook blob and the OS's own Exam Mode code straight from an OS
# image. Flash = the image at 0x80000000 (P1) and 0xA0000000 (P2); RAM 0x8C000000-
# 0x8CFFFFFF (P1) and its P2 mirror, and what Cpu.map adds. Calls to addresses in Cpu.traps run a Python
# stand-in instead (it sets r0 and returns to pr); reaching an address in Cpu.stops
# ends the run. Any instruction it does not know is an error, never skipped.
import struct

M = 0xFFFFFFFF


def s32(v):
    v &= M
    return v - (1 << 32) if v & 0x80000000 else v


def sx8(v):
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def sx12(v):
    v &= 0xFFF
    return v - 0x1000 if v & 0x800 else v


class Stop(Exception):
    pass


class Cpu:
    def __init__(self, image):
        self.flash = bytearray(image)
        self.ram = bytearray(16 << 20)
        self.r = [0] * 16
        self.pc = self.pr = self.gbr = self.mach = self.macl = 0
        self.t = 0
        self.sr = 0x700000F0  # SR without T (MD, RB, BL, IMASK 15 at reset)
        self.q = self.mq = 0  # SR.Q and SR.M (div0s, div0u, div1)
        self.traps = {}      # address -> fn(cpu); fn sets r0, the return to pr is done here
        self.stops = set()
        self.steps = 0
        self.max_steps = 2_000_000
        self.writes = []     # (address, size) of every store, for tests
        self.maps = []       # extra memory: (base, bytearray), see map()
        self.io = {}         # address -> device with read(n) and write(n, v): a register

    def map(self, base, size):
        """Add writable memory (on-chip RAM, SPU RAM, a port) at base; returns it."""
        buf = bytearray(size)
        self.maps.append((base & M, buf))
        return buf

    # memory
    def _where(self, a, n):
        a &= M
        for base, buf in self.maps:
            if base <= a and a + n <= base + len(buf):
                return buf, a - base, True
        if 0x80000000 <= a and a + n <= 0x80000000 + len(self.flash):
            return self.flash, a - 0x80000000, False
        if 0xA0000000 <= a and a + n <= 0xA0000000 + len(self.flash):
            return self.flash, a - 0xA0000000, False
        if 0x8C000000 <= a and a + n <= 0x8D000000:
            return self.ram, a - 0x8C000000, True
        if 0xAC000000 <= a and a + n <= 0xAD000000:
            return self.ram, a - 0xAC000000, True
        raise Stop('access to unmapped 0x%08X at pc 0x%08X' % (a, self.pc))

    def rd(self, a, n):
        if a % n:
            raise Stop('unaligned %d-byte read at 0x%08X' % (n, a))
        if a in self.io:
            return self.io[a].read(n) & ((1 << (8 * n)) - 1)
        buf, o, _ = self._where(a, n)
        return int.from_bytes(buf[o:o + n], 'big')

    def wr(self, a, n, v):
        if a % n:
            raise Stop('unaligned %d-byte write at 0x%08X' % (n, a))
        if a in self.io:
            self.io[a].write(n, v & ((1 << (8 * n)) - 1))
            self.writes.append((a & M, n))
            return
        buf, o, writable = self._where(a, n)
        if not writable:
            raise Stop('write to flash at 0x%08X (pc 0x%08X)' % (a, self.pc))
        buf[o:o + n] = (v & ((1 << (8 * n)) - 1)).to_bytes(n, 'big')
        self.writes.append((a & M, n))

    def rd_sx(self, a, n):
        v = self.rd(a, n)
        if n == 1:
            return sx8(v) & M
        if n == 2:
            return (v - 0x10000 if v & 0x8000 else v) & M
        return v

    def put(self, a, data):
        buf, o, _ = self._where(a, len(data))
        buf[o:o + len(data)] = data

    def get(self, a, n):
        buf, o, _ = self._where(a, n)
        return bytes(buf[o:o + n])

    # running
    def call(self, addr, args=(), sp=0x8C0F0000, ret=0x8CF00000):
        """Call addr(args...) like the OS would and return r0."""
        for i, v in enumerate(args):
            self.r[4 + i] = v & M
        self.r[15] = sp
        self.pr = ret
        self.stops.add(ret)
        self.run(addr)
        return self.r[0]

    def run(self, pc):
        self.pc = pc & M
        while True:
            if self.pc in self.stops:
                return self.pc
            if self.pc in self.traps:
                self.traps[self.pc](self)
                self.pc = self.pr
                continue
            self.steps += 1
            if self.steps > self.max_steps:
                raise Stop('too many steps')
            self.pc = self.exec(self.pc, False)

    def exec(self, pc, slot):
        """Execute the instruction at pc; return the next pc."""
        op = self.rd(pc, 2)
        r = self.r
        n = (op >> 8) & 15
        m = (op >> 4) & 15
        hi = op >> 12
        lo = op & 15
        nxt = pc + 2

        def branch(target, delayed):
            if slot:
                raise Stop('branch in a delay slot at 0x%08X' % pc)
            if delayed:
                self.exec(pc + 2, True)
            return target & M

        if op == 0x0009 or op == 0x00AB:              # nop, synco
            return nxt
        if op == 0x000B:                              # rts
            return branch(self.pr, True)
        if op == 0x0008:
            self.t = 0; return nxt
        if op == 0x0018:
            self.t = 1; return nxt
        if op == 0x0019:                              # div0u
            self.t = 0; self.q = self.mq = 0; return nxt
        if hi == 0:
            if lo == 3 and m in (0x8, 0x9, 0xA, 0xB, 0xE):   # pref ocbi ocbp ocbwb icbi
                return nxt
            if lo == 3 and m == 2:                    # braf
                return branch(pc + 4 + r[n], True)
            if lo == 3 and m == 0:                    # bsrf
                if slot:
                    raise Stop('branch in a delay slot')
                tgt = pc + 4 + r[n]
                self.pr = (pc + 4) & M
                self.exec(pc + 2, True)
                return tgt & M
            if lo in (4, 5, 6):                       # mov.x Rm,@(R0,Rn)
                sz = {4: 1, 5: 2, 6: 4}[lo]
                self.wr((r[0] + r[n]) & M, sz, r[m]); return nxt
            if lo in (0xC, 0xD, 0xE):                 # mov.x @(R0,Rm),Rn
                sz = {0xC: 1, 0xD: 2, 0xE: 4}[lo]
                r[n] = self.rd_sx((r[0] + r[m]) & M, sz); return nxt
            if lo == 7:                               # mul.l
                self.macl = (r[n] * r[m]) & M; return nxt
            if op & 0xF0FF == 0x0029:
                r[n] = self.t; return nxt
            if op & 0xF0FF == 0x002A:
                r[n] = self.pr; return nxt
            if op & 0xF0FF == 0x000A:
                r[n] = self.mach; return nxt
            if op & 0xF0FF == 0x001A:
                r[n] = self.macl; return nxt
            if op & 0xF0FF == 0x0012:
                r[n] = self.gbr; return nxt
            if op & 0xF0FF == 0x0002:                 # stc sr
                r[n] = (self.sr & ~1) | self.t; return nxt
        if hi == 1:                                   # mov.l Rm,@(disp,Rn)
            self.wr((r[n] + lo * 4) & M, 4, r[m]); return nxt
        if hi == 2:
            if lo in (0, 1, 2):
                self.wr(r[n], 1 << lo, r[m]); return nxt
            if lo in (4, 5, 6):
                sz = {4: 1, 5: 2, 6: 4}[lo]
                a = (r[n] - sz) & M
                self.wr(a, sz, r[m]); r[n] = a; return nxt
            if lo == 7:                               # div0s
                self.q = r[n] >> 31; self.mq = r[m] >> 31; self.t = self.q ^ self.mq; return nxt
            if lo == 8:
                self.t = int((r[n] & r[m]) == 0); return nxt
            if lo == 9:
                r[n] &= r[m]; return nxt
            if lo == 0xA:
                r[n] ^= r[m]; return nxt
            if lo == 0xB:
                r[n] |= r[m]; return nxt
            if lo == 0xC:                             # cmp/str
                x = r[n] ^ r[m]
                self.t = int(any(((x >> s) & 0xFF) == 0 for s in (0, 8, 16, 24))); return nxt
            if lo == 0xD:                             # xtrct
                r[n] = ((r[m] << 16) | (r[n] >> 16)) & M; return nxt
            if lo == 0xE:                             # mulu.w
                self.macl = (r[n] & 0xFFFF) * (r[m] & 0xFFFF); return nxt
            if lo == 0xF:                             # muls.w
                a = r[n] & 0xFFFF; b = r[m] & 0xFFFF
                a = a - 0x10000 if a & 0x8000 else a
                b = b - 0x10000 if b & 0x8000 else b
                self.macl = (a * b) & M; return nxt
        if hi == 3:
            if lo == 0:
                self.t = int(r[n] == r[m]); return nxt
            if lo == 2:
                self.t = int(r[n] >= r[m]); return nxt
            if lo == 3:
                self.t = int(s32(r[n]) >= s32(r[m])); return nxt
            if lo == 6:
                self.t = int(r[n] > r[m]); return nxt
            if lo == 7:
                self.t = int(s32(r[n]) > s32(r[m])); return nxt
            if lo == 8:
                r[n] = (r[n] - r[m]) & M; return nxt
            if lo == 0xC:
                r[n] = (r[n] + r[m]) & M; return nxt
            if lo == 0xE:                             # addc
                s = r[n] + r[m] + self.t
                r[n] = s & M; self.t = s >> 32; return nxt
            if lo == 0xA:                             # subc
                s = r[n] - r[m] - self.t
                self.t = int(s < 0); r[n] = s & M; return nxt
            if lo == 4:                               # div1 (the manual's steps)
                old_q, self.q = self.q, r[n] >> 31
                t2 = r[m]
                v = ((r[n] << 1) | self.t) & M
                if old_q == self.mq:
                    nv = (v - t2) & M; c = int(nv > v)
                else:
                    nv = (v + t2) & M; c = int(nv < v)
                r[n] = nv
                if old_q == 0:
                    self.q = (c if self.q == 0 else 1 - c) if self.mq == 0 else ((1 - c) if self.q == 0 else c)
                else:
                    self.q = (c if self.q == 0 else 1 - c) if self.mq == 0 else ((1 - c) if self.q == 0 else c)
                self.t = int(self.q == self.mq); return nxt
            if lo == 5:                               # dmulu.l
                p = r[n] * r[m]; self.mach = p >> 32; self.macl = p & M; return nxt
            if lo == 0xD:
                p = s32(r[n]) * s32(r[m]); self.mach = (p >> 32) & M; self.macl = p & M; return nxt
        if hi == 4:
            k = op & 0xFF
            if k == 0x10:                             # dt
                r[n] = (r[n] - 1) & M; self.t = int(r[n] == 0); return nxt
            if k == 0x11:
                self.t = int(s32(r[n]) >= 0); return nxt
            if k == 0x15:
                self.t = int(s32(r[n]) > 0); return nxt
            if k == 0x00:
                self.t = r[n] >> 31; r[n] = (r[n] << 1) & M; return nxt
            if k == 0x01:
                self.t = r[n] & 1; r[n] >>= 1; return nxt
            if k == 0x20:
                self.t = r[n] >> 31; r[n] = (r[n] << 1) & M; return nxt
            if k == 0x21:
                self.t = r[n] & 1; r[n] = (s32(r[n]) >> 1) & M; return nxt
            if k == 0x04:
                self.t = r[n] >> 31; r[n] = ((r[n] << 1) | self.t) & M; return nxt
            if k == 0x24:                             # rotcl
                t = self.t; self.t = r[n] >> 31; r[n] = ((r[n] << 1) | t) & M; return nxt
            if k == 0x25:                             # rotcr
                t = self.t; self.t = r[n] & 1; r[n] = (r[n] >> 1) | (t << 31); return nxt
            if k == 0x05:
                self.t = r[n] & 1; r[n] = (r[n] >> 1) | (self.t << 31); return nxt
            if k in (0x08, 0x18, 0x28):
                r[n] = (r[n] << {0x08: 2, 0x18: 8, 0x28: 16}[k]) & M; return nxt
            if k in (0x09, 0x19, 0x29):
                r[n] >>= {0x09: 2, 0x19: 8, 0x29: 16}[k]; return nxt
            if k == 0x2B:                             # jmp
                return branch(r[n], True)
            if k == 0x0B:                             # jsr
                if slot:
                    raise Stop('branch in a delay slot')
                tgt = r[n]
                self.pr = (pc + 4) & M
                self.exec(pc + 2, True)
                return tgt
            if k == 0x22:
                a = (r[n] - 4) & M; self.wr(a, 4, self.pr); r[n] = a; return nxt
            if k == 0x26:
                self.pr = self.rd(r[n], 4); r[n] = (r[n] + 4) & M; return nxt
            if k == 0x02:
                a = (r[n] - 4) & M; self.wr(a, 4, self.mach); r[n] = a; return nxt
            if k == 0x12:
                a = (r[n] - 4) & M; self.wr(a, 4, self.macl); r[n] = a; return nxt
            if k == 0x13:
                a = (r[n] - 4) & M; self.wr(a, 4, self.gbr); r[n] = a; return nxt
            if k == 0x06:
                self.mach = self.rd(r[n], 4); r[n] = (r[n] + 4) & M; return nxt
            if k == 0x16:
                self.macl = self.rd(r[n], 4); r[n] = (r[n] + 4) & M; return nxt
            if k == 0x17:
                self.gbr = self.rd(r[n], 4); r[n] = (r[n] + 4) & M; return nxt
            if k == 0x2A:
                self.pr = r[n]; return nxt
            if k == 0x0A:
                self.mach = r[n]; return nxt
            if k == 0x1A:
                self.macl = r[n]; return nxt
            if k == 0x1E:
                self.gbr = r[n]; return nxt
            if k == 0x0E:                             # ldc sr
                self.sr = r[n] & ~1 & 0x700083F3; self.t = r[n] & 1; return nxt
            if lo == 0xC:                             # shad
                s = r[m]
                if s32(s) >= 0:
                    r[n] = (r[n] << (s & 31)) & M
                elif s & 31 == 0:
                    r[n] = M if r[n] >> 31 else 0
                else:
                    r[n] = (s32(r[n]) >> (32 - (s & 31))) & M
                return nxt
            if lo == 0xD:                             # shld
                s = r[m]
                if s32(s) >= 0:
                    r[n] = (r[n] << (s & 31)) & M
                elif s & 31 == 0:
                    r[n] = 0
                else:
                    r[n] = r[n] >> (32 - (s & 31))
                return nxt
        if hi == 5:                                   # mov.l @(disp,Rm),Rn
            r[n] = self.rd((r[m] + lo * 4) & M, 4); return nxt
        if hi == 6:
            if lo in (0, 1, 2):
                r[n] = self.rd_sx(r[m], 1 << lo); return nxt
            if lo == 3:
                r[n] = r[m]; return nxt
            if lo in (4, 5, 6):
                sz = 1 << (lo - 4)
                v = self.rd_sx(r[m], sz)
                if n != m:
                    r[m] = (r[m] + sz) & M
                r[n] = v; return nxt
            if lo == 7:
                r[n] = (~r[m]) & M; return nxt
            if lo == 8:
                v = r[m]; r[n] = (v & 0xFFFF0000) | ((v & 0xFF) << 8) | ((v >> 8) & 0xFF); return nxt
            if lo == 9:
                v = r[m]; r[n] = ((v << 16) | (v >> 16)) & M; return nxt
            if lo == 0xA:                             # negc
                s = -r[m] - self.t; self.t = int(s < 0); r[n] = s & M; return nxt
            if lo == 0xB:
                r[n] = (-r[m]) & M; return nxt
            if lo == 0xC:
                r[n] = r[m] & 0xFF; return nxt
            if lo == 0xD:
                r[n] = r[m] & 0xFFFF; return nxt
            if lo == 0xE:
                r[n] = sx8(r[m]) & M; return nxt
            if lo == 0xF:
                v = r[m] & 0xFFFF; r[n] = (v - 0x10000 if v & 0x8000 else v) & M; return nxt
        if hi == 7:
            r[n] = (r[n] + sx8(op)) & M; return nxt
        if hi == 8:
            d = op & 0xFF
            if n == 0x0:
                self.wr((r[m] + lo) & M, 1, r[0]); return nxt
            if n == 0x1:
                self.wr((r[m] + lo * 2) & M, 2, r[0]); return nxt
            if n == 0x4:
                r[0] = self.rd_sx((r[m] + lo) & M, 1); return nxt
            if n == 0x5:
                r[0] = self.rd_sx((r[m] + lo * 2) & M, 2); return nxt
            if n == 0x8:
                self.t = int(r[0] == (sx8(d) & M)); return nxt
            if n == 0x9:
                return branch(pc + 4 + sx8(d) * 2, False) if self.t else nxt
            if n == 0xB:
                return branch(pc + 4 + sx8(d) * 2, False) if not self.t else nxt
            if n == 0xD:
                if self.t:
                    return branch(pc + 4 + sx8(d) * 2, True)
                return nxt
            if n == 0xF:
                if not self.t:
                    return branch(pc + 4 + sx8(d) * 2, True)
                return nxt
        if hi == 9:
            r[n] = self.rd_sx(pc + 4 + (op & 0xFF) * 2, 2); return nxt
        if hi == 0xA:
            return branch(pc + 4 + sx12(op) * 2, True)
        if hi == 0xB:
            if slot:
                raise Stop('branch in a delay slot')
            tgt = pc + 4 + sx12(op) * 2
            self.pr = (pc + 4) & M
            self.exec(pc + 2, True)
            return tgt & M
        if hi == 0xC:
            d = op & 0xFF
            if n == 7:
                r[0] = ((pc & ~3) + 4 + d * 4) & M; return nxt
            if n == 8:
                self.t = int((r[0] & d) == 0); return nxt
            if n == 9:
                r[0] &= d; return nxt
            if n == 0xA:
                r[0] ^= d; return nxt
            if n == 0xB:
                r[0] |= d; return nxt
            if n == 0x0:
                self.wr((self.gbr + d) & M, 1, r[0]); return nxt
            if n == 0x1:
                self.wr((self.gbr + d * 2) & M, 2, r[0]); return nxt
            if n == 0x2:
                self.wr((self.gbr + d * 4) & M, 4, r[0]); return nxt
            if n == 0x4:
                r[0] = self.rd_sx((self.gbr + d) & M, 1); return nxt
            if n == 0x5:
                r[0] = self.rd_sx((self.gbr + d * 2) & M, 2); return nxt
            if n == 0x6:
                r[0] = self.rd((self.gbr + d * 4) & M, 4); return nxt
        if hi == 0xD:
            r[n] = self.rd(((pc & ~3) + 4 + (op & 0xFF) * 4) & M, 4); return nxt
        if hi == 0xE:
            r[n] = sx8(op) & M; return nxt
        raise Stop('unknown instruction %04X at 0x%08X' % (op, pc))


# The Exam Mode record log (see NOTES.md): 0x800 slots of 64 bytes at flash
# 0xB20000. A record is committed when its first u16 is 0x0FFF; u16 at +2 is the
# state (0x95FF on, 0x9505 off), u16 at +4 the exam type.
LOG_OFF, LOG_SLOTS, SLOT = 0xB20000, 0x800, 64
EXAM_ON, EXAM_OFF = 0x95FF, 0x9505


def record(state, kind=1, marker=0x0FFF):
    rec = bytearray(b'\xff' * SLOT)
    rec[0:6] = struct.pack('>HHH', marker, state, kind)
    return bytes(rec)


def put_log(image, records):
    """Copy of image with the log area holding records (bytes of 64), rest erased."""
    d = bytearray(image)
    d[LOG_OFF:LOG_OFF + LOG_SLOTS * SLOT] = b'\xff' * (LOG_SLOTS * SLOT)
    for i, rec in enumerate(records):
        d[LOG_OFF + i * SLOT:LOG_OFF + (i + 1) * SLOT] = rec
    return bytes(d)
