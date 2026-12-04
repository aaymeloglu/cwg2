#!/usr/bin/env python3
"""Stage 40: accesses to leader-record fields. A based memory operand at one of the given displacements is
reported when one of the previous 12 instructions (same linear run) loads the leader table pointer
[0x7d0d04] (tag L) or the next-file leader table [0x517a64] (tag N), or computes the 0xa0 stride
(`lea r,[r+r*4]` then `shl r,5`; tag S). R/W/L(ea) per instruction. Heuristic: a hit through a pointer
saved earlier (a loop cursor) is missed; read the listed functions' loops by hand. Read-only.
usage: scan_leader_fields.py disp [disp ...]   (hex)"""
import sys, bisect
args = sys.argv[1:]
sys.argv = sys.argv[:1]
exec(open("/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py").read().split("if __name__")[0])
from capstone import x86
md.detail = True
disps = {int(a, 16) for a in args}
fstarts = sorted(int(l.split()[0], 16) for l in open("/Users/aaymeloglu/git/cwg2/re/functions.txt"))
def fn(a): return fstarts[bisect.bisect_right(fstarts, a) - 1]
RO = {"cmp", "test", "push", "fild", "fld", "fcomp", "fcom", "fiadd", "fimul", "fidiv", "fisub"}
n, s, vsz, raw, rsz = secs[0]
code = data[raw:raw + rsz]
pc, win = 0, []
while pc < len(code):
    got = False
    for ins in md.disasm(code[pc:pc + 0x4000], s + pc):
        got = True
        tags = set()
        for j, w in enumerate(win):
            if "0x7d0d04" in w.op_str: tags.add("L")
            if "0x517a64" in w.op_str: tags.add("N")
            if w.mnemonic == "lea" and "*4]" in w.op_str and j + 1 < len(win) and \
                    win[j + 1].mnemonic == "shl" and win[j + 1].op_str.endswith(", 5"): tags.add("S")
        for i, op in enumerate(ins.operands):
            if op.type != x86.X86_OP_MEM or (op.mem.base == 0 and op.mem.index == 0): continue
            if op.mem.base in (x86.X86_REG_ESP,) : continue
            if (op.mem.disp & 0xffffffff) in disps and tags:
                k = "L" if ins.mnemonic == "lea" else ("W" if i == 0 and ins.mnemonic not in RO else "R")
                print("%08x %08x %s %-3s %s %s" % (fn(ins.address), ins.address, k, "".join(sorted(tags)),
                                                     ins.mnemonic, ins.op_str))
        win = (win + [ins])[-12:]
        pc = ins.address + ins.size - s
    if not got:
        pc += 1; win = []
