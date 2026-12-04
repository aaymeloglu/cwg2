#!/usr/bin/env python3
"""Stage 40: every instruction in Cwg2.exe .text with a based memory operand (base or index register) at one of
the given displacements, read or write. For each hit: function start, address, R/W/L (L = lea), and flags for
whether the function also references by absolute address the unit table pointer [0x7d0fc0] (U), the org table
pointer [0x7d0fc4] (O), the leader table pointer [0x7d0d04] (L), or the next-file org table [0x516f48] (N).
Linear sweep, read-only.
usage: scan_disp_access.py disp [disp ...]   (hex)"""
import sys, bisect
args = sys.argv[1:]
sys.argv = sys.argv[:1]
exec(open("/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py").read().split("if __name__")[0])
from capstone import x86
md.detail = True
disps = {int(a, 16) for a in args}
fstarts = sorted(int(l.split()[0], 16) for l in open("/Users/aaymeloglu/git/cwg2/re/functions.txt"))
def fn(a): return fstarts[bisect.bisect_right(fstarts, a) - 1]
TABLES = {0x7d0fc0: "U", 0x7d0fc4: "O", 0x7d0d04: "L", 0x516f48: "N"}
RO = {"cmp", "test", "push", "fild", "fld", "fcomp", "fcom", "fiadd", "fimul", "fidiv", "fisub"}
n, s, vsz, raw, rsz = secs[0]
code = data[raw:raw + rsz]
hits, refs = [], {}
pc = 0
while pc < len(code):
    got = False
    for ins in md.disasm(code[pc:pc + 0x4000], s + pc):
        got = True
        f = fn(ins.address)
        for i, op in enumerate(ins.operands):
            if op.type != x86.X86_OP_MEM: continue
            d = op.mem.disp & 0xffffffff
            if op.mem.base == 0 and op.mem.index == 0:
                if d in TABLES: refs.setdefault(f, set()).add(TABLES[d])
            elif d in disps and op.mem.base not in (x86.X86_REG_ESP, x86.X86_REG_EBP) or (
                    d in disps and op.mem.index != 0):
                kind = "L" if ins.mnemonic == "lea" else ("W" if i == 0 and ins.mnemonic not in RO else "R")
                hits.append((f, ins.address, kind, ins.mnemonic, ins.op_str))
        pc = ins.address + ins.size - s
    if not got:
        pc += 1
for f, a, k, m, o in hits:
    print("%08x %08x %s %-4s %s %s" % (f, a, k, "".join(sorted(refs.get(f, ()))) or "-", m, o))
