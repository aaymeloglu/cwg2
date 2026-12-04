#!/usr/bin/env python3
"""Linear-sweep scan of Cwg2.exe .text for instructions whose memory displacement or immediate falls in
any given [lo,hi) range. Prints func start (from re/functions.txt), address, R/W, instruction. Read-only.
usage: scan_ranges.py lo:hi [lo:hi ...]   (hex)"""
import sys, bisect
sys.argv, args = sys.argv[:1], sys.argv[1:]
exec(open("/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py").read().split("if __name__")[0])
from capstone import x86
md.detail = True
rng = []
for a in args:
    lo, hi = a.split(":"); rng.append((int(lo, 16), int(hi, 16)))
fstarts = sorted(int(l.split()[0], 16) for l in open("/Users/aaymeloglu/git/cwg2/re/functions.txt"))
def inr(v): return any(lo <= v < hi for lo, hi in rng)
n, s, vsz, raw, rsz = secs[0]
code = data[raw:raw + rsz]
pc = 0
while pc < len(code):
    got = False
    for ins in md.disasm(code[pc:pc + 0x4000], s + pc):
        got = True
        for i, op in enumerate(ins.operands):
            v = None
            if op.type == x86.X86_OP_MEM and op.mem.base == 0: v = op.mem.disp & 0xffffffff
            elif op.type == x86.X86_OP_MEM: v = op.mem.disp & 0xffffffff  # base+disp still captured
            elif op.type == x86.X86_OP_IMM: v = op.imm & 0xffffffff
            if v is not None and inr(v):
                w = "W" if (i == 0 and op.type == x86.X86_OP_MEM and ins.mnemonic not in ("cmp", "test", "push")) else ("I" if op.type == x86.X86_OP_IMM else " ")
                f = fstarts[bisect.bisect_right(fstarts, ins.address) - 1]
                print("%08x %08x %s %s %s" % (f, ins.address, w, ins.mnemonic, ins.op_str))
        pc = ins.address + ins.size - s
    if not got:
        pc += 1
