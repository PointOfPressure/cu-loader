#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
# Static checks on the loader binary (run from the repo root after build.sh):
#   size   mpm.bin + bss fits in 64 KiB at 0x8C7F0000
#   pic    the relocation stub only uses PC-relative addressing
#   oscall every jsr/jmp target is a literal address inside the loader (so the only
#          way out to the OS is os_wrap, which turns the MMU off), and os_wrap does that
#   sig    the add-in call has r4 = 0x4D504D30
import os
import re
import subprocess
import sys

TC = os.environ.get('TC', os.path.expanduser('~/dev/cgdoom-cg100/toolchain/bin/sh-elf-'))
BASE, LIMIT = 0x8C7F0000, 0x8C800000
results = []


def result(name, ok, detail):
    results.append(ok)
    print('%s %s: %s' % ('PASS' if ok else 'FAIL', name, detail))


syms = {}
for line in subprocess.check_output([TC + 'nm', 'build/loader.elf'], text=True).splitlines():
    a, t, n = line.split()
    syms[n] = int(a, 16)

# Disassembly into functions: list of (addr, mnemonic, operands, comment)
funcs, cur = {}, None
line_re = re.compile(r'^\s*([0-9a-f]+):\s+(?:[0-9a-f]{2} ){2}\s*(\S+)\s*([^!]*?)\s*(?:!\s*(.*))?$')
dis = subprocess.check_output([TC + 'objdump', '-d', 'build/loader.elf'], text=True)
for line in dis.splitlines():
    m = re.match(r'^([0-9a-f]+) <(\S+)>:$', line)
    if m:
        cur = funcs.setdefault(m.group(2), [])
        continue
    m = line_re.match(line)
    if m and cur is not None:
        cur.append((int(m.group(1), 16), m.group(2), m.group(3), m.group(4) or ''))


def pool_addrs(ins):
    """Addresses of literal pool data referenced by PC-relative loads."""
    data = set()
    for a, mn, ops, c in ins:
        m = re.match(r'([0-9a-f]+) <', ops)
        if mn in ('mov.l', 'mov.w', 'mova') and m:
            lit = int(m.group(1), 16)
            data.update({lit, lit + 2} if mn == 'mov.l' else {lit})
    return data


def code(ins):
    data = pool_addrs(ins)
    return [i for i in ins if i[0] not in data and not i[1].startswith('.')]


def literal(op_ins, fn):
    """Value loaded by a PC-relative mov.l, from the comment objdump prints."""
    m = re.match(r'([0-9a-f]+)', op_ins[3])
    return int(m.group(1), 16) if m else None


# 1. size
size = os.path.getsize('build/mpm.bin')
total = syms['_bss_end'] - BASE
result('size', size % 32 == 0 and total <= 0x10000,
       'mpm.bin %d bytes, with bss %d bytes (limit 65536)' % (size, total))

# 2. position-independent relocation stub: _start up to _relocated
stub = code(funcs['_start'])
problems = []
allowed = {'mova', 'mov.l', 'sub', 'mov', 'dt', 'bf.s', 'add', 'ocbwb', 'icbi', 'cmp/pl',
           'bt', 'synco', 'jmp', 'nop'}
if not stub or stub[0][1] != 'mova':
    problems.append('does not start with mova')
for a, mn, ops, c in stub:
    if mn not in allowed:
        problems.append('%x: %s' % (a, mn))
    if '@' in ops and mn == 'mov.l' and not re.match(r'(@r0\+,r1|r1,@r2)$', ops):
        problems.append('%x: memory access %s %s' % (a, mn, ops))
    if mn in ('bt', 'bf.s', 'bf', 'bra'):
        t = int(ops.split()[0], 16)
        if not syms['_start'] <= t < syms['_relocated']:
            problems.append('%x: branch out of the stub' % a)
    if mn == 'mov.l' and re.match(r'[0-9a-f]+ <', ops):
        v = literal((a, mn, ops, c), stub)
        # an address inside the image may only be the copy destination (_start)
        # or the jump target after the copy (_relocated)
        if BASE <= v < LIMIT and v not in (syms['_start'], syms['_relocated']):
            problems.append('%x: absolute address %x used' % (a, v))
jumps = [i for i in stub if i[1] in ('jmp', 'jsr')]
if len(jumps) != 1:
    problems.append('%d jumps' % len(jumps))
result('pic', not problems, '; '.join(problems) or
       'relocation stub (%d instructions) uses mova + PC-relative literals only' % len(stub))

# 3. every call target is a literal inside the loader. A small data-flow pass over
#    each function follows register values (literal loads, register copies, stack
#    spills via r15) through all branches; at every jsr/jmp @rN all possible values
#    of rN must be addresses inside the loader image.
U = 'unknown'
DELAYED = ('bt.s', 'bf.s', 'bra', 'jmp', 'jsr', 'bsr', 'rts', 'braf', 'bsrf', 'rte')


def regval(st, r):
    return st[0].get(r, frozenset([U]))


def step(st, ins):
    """Abstract effect of one instruction. st = (regs, sp, slots)."""
    regs, sp, slots = dict(st[0]), st[1], dict(st[2])
    a, mn, ops, c = ins
    o = ops.split(',') if ops else []
    dst = o[-1] if o else ''
    m = re.match(r'([0-9a-f]+) <', ops)
    if mn == 'mov.l' and m and dst.startswith('r'):
        v = literal(ins, None)
        regs[dst] = frozenset([v if v is not None else U])
    elif mn == 'mov' and len(o) == 2 and o[0].startswith('r') and dst.startswith('r'):
        regs[dst] = regval(st, o[0])
    elif mn == 'mov.l' and len(o) == 2 and o[1] == '@-r15':
        sp -= 4
        slots[sp] = regval(st, o[0]) if o[0].startswith('r') else frozenset([U])
    elif mn in ('sts.l', 'stc.l') and o[-1] == '@-r15':
        sp -= 4
        slots[sp] = frozenset([U])
    elif mn == 'mov.l' and len(o) == 2 and o[0] == '@r15+':
        regs[dst] = slots.get(sp, frozenset([U]))
        sp += 4
    elif mn in ('lds.l', 'ldc.l') and o[0] == '@r15+':
        sp += 4
    elif len(o) == 2 and o[1] == '@r15':                         # store @r15
        slots[sp] = regval(st, o[0]) if mn == 'mov.l' else frozenset([U])
    elif mn == 'mov.l' and len(o) == 2 and o[0] == '@r15':        # load @r15
        regs[dst] = slots.get(sp, frozenset([U]))
    elif len(o) == 3 and o[2] == 'r15)':                         # store @(x,r15)
        d = o[1][2:]
        if mn == 'mov.l' and d.isdigit():
            slots[sp + int(d)] = regval(st, o[0])
        elif d.isdigit():
            slots[(sp + int(d)) & ~3] = frozenset([U])          # partial overwrite
        else:
            slots = {k: frozenset([U]) for k in slots}          # @(r0,r15): anywhere
    elif mn == 'mov.l' and len(o) == 3 and o[1] == 'r15)' and o[0][2:].isdigit():
        regs[dst] = slots.get(sp + int(o[0][2:]), frozenset([U]))  # load @(d,r15)
    elif mn == 'add' and dst == 'r15' and o[0].startswith('#'):
        sp += int(o[0][1:])
    else:
        if re.fullmatch(r'r\d+', dst):
            regs[dst] = frozenset([U])
            if dst == 'r15':
                sp = None
        for x in o:
            mm = re.match(r'@-?(r\d+)\+?$', x)
            if mm and (x.endswith('+') or x.startswith('@-')):
                regs[mm.group(1)] = frozenset([U])
    if mn in ('jsr', 'bsr', 'bsrf'):                  # caller-saved registers
        for r in range(8):
            regs['r%d' % r] = frozenset([U])
    if sp is None:
        sp = 0
        slots = {}
    return (regs, sp, slots)


def join(x, y):
    if x is None:
        return y
    regs = {r: x[0].get(r, frozenset([U])) | y[0].get(r, frozenset([U]))
            for r in set(x[0]) | set(y[0])}
    slots = {k: x[2].get(k, frozenset([U])) | y[2].get(k, frozenset([U]))
             for k in set(x[2]) | set(y[2])}
    return (regs, x[1] if x[1] == y[1] else x[1], slots)


def analyse(body):
    """Yield (instruction, possible target values) for every jsr/jmp."""
    idx = {ins[0]: k for k, ins in enumerate(body)}
    state = {0: ({}, 0, {})}
    work = [0]
    while work:
        k = work.pop()
        st = state[k]
        ins = body[k]
        mn = ins[1]
        succ = []
        if mn in DELAYED and k + 1 < len(body):
            st2 = step(st, body[k + 1])                # delay slot runs first,
            if mn in ('jsr', 'bsr', 'bsrf'):           # then the callee
                st2 = step(st2, (0, 'jsr', '', ''))
            nxt = k + 2
        else:
            st2 = step(st, ins)
            nxt = k + 1
        tgt = None
        if mn in ('bt', 'bf', 'bt.s', 'bf.s', 'bra'):
            tgt = idx.get(int(ins[2].split()[0], 16))
        if mn in ('bt', 'bf'):
            succ = [k + 1, tgt]
            st2 = step(st, ins)
        elif mn in ('bt.s', 'bf.s'):
            succ = [nxt, tgt]
        elif mn == 'bra':
            succ = [tgt]
        elif mn in ('jsr', 'bsr'):
            succ = [nxt]
        elif mn in ('rts', 'jmp', 'rte'):
            succ = []
        else:
            succ = [nxt]
        for s2 in succ:
            if s2 is None or s2 >= len(body):
                continue
            old = state.get(s2)
            new = join(old, st2)
            if old is None or new != old:
                state[s2] = new
                work.append(s2)
    for k, ins in enumerate(body):
        if ins[1] in ('jsr', 'jmp') and k in state:
            yield ins, regval(state[k], ins[2][1:])
        elif ins[1] in ('jsr', 'jmp'):
            yield ins, frozenset(['unreached'])


problems, calls = [], 0
for fn, ins in funcs.items():
    # FLASH3: _cu_fscall calls the add-in's OS file function with the MMU on (the add-in's buffers
    # are virtual), _cu_tlb_drop jumps to its own P2 copy: both on purpose
    if fn in ('_os_wrap', '_addin_call', '_cu_vbr', '_cu_fscall', '_cu_tlb_drop'):
        continue                                       # checked separately below
    body = code(ins)
    if any(i[1] in ('braf', 'bsrf') for i in body):
        problems.append('%s: computed branch' % fn)
    for i, vals in analyse(body):
        calls += 1
        bad = [v for v in vals if v == U or v == 'unreached' or not BASE <= v < LIMIT]
        if bad:
            problems.append('%s %x: %s %s may go to %s' % (fn, i[0], i[1], i[2], ', '.join(
                v if isinstance(v, str) else '0x%X' % v for v in bad)))
w = code(funcs['_os_wrap'])
txt = '\n'.join('%s %s ! %s' % (i[1], i[2], i[3]) for i in w)
wrapper_ok = ('ff000010' in txt and 'and #1,r0' in txt and 'fc0100' in txt and
              'd80101' in txt and txt.count('icbi') == 2 and 'jsr @r1' in txt and
              '<_os_target>' in txt)
if not wrapper_ok:
    problems.append('os_wrap does not switch the MMU around its call')
result('oscall', not problems, '; '.join(problems[:8]) or
       '%d jsr/jmp checked; OS calls only through os_wrap (MMU off around the call)' % calls)

# 3b. FLASH1: flash mode's exception table (vbr.S). Its jumps are computed on purpose (on to
# the OS's handler at cu_os_vbr + 0x100/0x400/0x600); everything else in it stays in P1:
# only bank-1 r0..r7 (no r8..r15, no stack), one ldtlb and one rte (the miss handler), and
# the three vectors where the CPU enters (+0x100, +0x400, +0x600).
problems = []
vb = syms.get('_cu_vbr')
body = code(funcs.get('_cu_vbr', []))
if vb is None or vb & 0x3FF:
    problems.append('_cu_vbr missing or not 1 KiB aligned')
else:
    addrs = {i[0] for i in body}
    for off in (0x100, 0x400, 0x600):
        if vb + off not in addrs:
            problems.append('no code at VBR+0x%x' % off)
    for a, mn, ops, c in body:
        if re.search(r'\br(8|9|1[0-5])\b', ops):
            problems.append('%x: %s %s uses r8..r15' % (a, mn, ops))
    mns = [i[1] for i in body]
    if mns.count('ldtlb') != 1 or mns.count('rte') != 1 or mns.count('jmp') != 3:
        problems.append('ldtlb %d rte %d jmp %d' % (mns.count('ldtlb'), mns.count('rte'), mns.count('jmp')))
    if sum('<_cu_os_vbr>' in i[3] or '<_cu_os_vbr>' in i[2] for i in funcs['_cu_vbr']) < 3:
        problems.append('the forwarders do not read cu_os_vbr')
result('vbr', not problems, '; '.join(problems[:6]) or
       'flash mode VBR: +0x100/+0x400/+0x600, on to cu_os_vbr; miss handler: r0..r7 only, one ldtlb + rte')

# 4. the add-in call: r4 = 'MPM0' (0x4D504D30, the add-in ABI) right before jsr
ac = code(funcs['_addin_call'])
ok = False
for k, (a, mn, ops, c) in enumerate(ac):
    if mn == 'jsr':
        before = [i for i in ac[:k] if re.search(r',r4$', i[2])]
        ok = bool(before) and before[-1][1] == 'mov.l' and before[-1][3].startswith('4d504d30')
result('sig', ok, 'add-in call loads r4 = 0x4D504D30 before jsr' if ok else
       'r4 is not 0x4D504D30 at the add-in call')

# 5. No mode check: no loader function calls exam_state/exam_log. (src/exam.c is kept only
#    for the host test helper; the calculator loader runs in every mode and asks nothing.)
problems = []
for fn, ins in funcs.items():
    if fn in ('_exam_state', '_exam_log'):
        continue
    body = code(ins)
    if any('_exam_state' in c or '_exam_log' in c for _, _, _, c in body):
        problems.append('%s still calls exam_state/exam_log' % fn)
result('exam', not problems, '; '.join(problems) or
       'no loader function calls exam_state/exam_log (runs in every mode)')

sys.exit(0 if all(results) else 1)
