#!/usr/bin/env python3
"""Stage 40 (#140): every instruction in Cwg2.exe .text that WRITES memory at displacement 0xd4 (any base),
plus every write at displacement 0x44 (the loader's piVar6 = rec+0x90 view: 0x90+0x44 = 0xd4).
For each hit: function start, address, instruction, and whether the function also references the unit table
pointer [0x7d0fc0] (U) and/or the org table pointer [0x7d0fc4] (O). Linear sweep, read-only.
usage: scan_d4_writers.py [disp ...]   (hex; default d4)"""
import sys, bisect
args = sys.argv[1:] or ["d4"]
sys.argv = sys.argv[:1]
exec(open("/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py").read().split("if __name__")[0])
from capstone import x86
md.detail = True
disps = {int(a, 16) for a in args}
fstarts = sorted(int(l.split()[0], 16) for l in open("/Users/aaymeloglu/git/cwg2/re/functions.txt"))
def fn(a): return fstarts[bisect.bisect_right(fstarts, a) - 1]
WR = {"mov", "add", "sub", "inc", "dec", "or", "and", "xor", "adc", "sbb", "neg", "not", "shl", "shr", "sar",
      "pop", "movsd", "stosd", "fstp", "fistp", "fist", "fst", "xchg"}
n, s, vsz, raw, rsz = secs[0]
code = data[raw:raw + rsz]
hits, uref, oref = [], set(), set()
pc = 0
while pc < len(code):
    got = False
    for ins in md.disasm(code[pc:pc + 0x4000], s + pc):
        got = True
        f = fn(ins.address)
        for i, op in enumerate(ins.operands):
            if op.type == x86.X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0:
                v = op.mem.disp & 0xffffffff
                if v == 0x7d0fc0: uref.add(f)
                if v == 0x7d0fc4: oref.add(f)
            if (i == 0 and op.type == x86.X86_OP_MEM and (op.mem.base != 0 or op.mem.index != 0)
                    and (op.mem.disp & 0xffffffff) in disps and ins.mnemonic in WR):
                hits.append((f, ins.address, ins.mnemonic, ins.op_str))
        pc = ins.address + ins.size - s
    if not got:
        pc += 1
for f, a, m, o in hits:
    print("%08x %08x %s%s %s %s" % (f, a, "U" if f in uref else "-", "O" if f in oref else "-", m, o))
