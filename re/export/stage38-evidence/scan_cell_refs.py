#!/usr/bin/env python3
"""Linear-sweep scan of Cwg2.exe .text for instructions whose memory operand or immediate is one of
the given cell-field addresses (cell base 0x636340: +0x40/+0x44 list8 = 0x636380/84, +0xa4 = 0x6363e4).
Prints address, instruction, and W when the memory operand is the destination. Read-only.
usage: scan_cell_refs.py [hexaddr ...]"""
import sys, struct
sys.argv, args = sys.argv[:1], sys.argv[1:]
exec(open("/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py").read().split("if __name__")[0])
from capstone import x86
md.detail = True
targets = {int(a, 16) for a in args} or {0x636380, 0x636384, 0x6363e4}
n, s, vsz, raw, rsz = secs[0]
code = data[raw:raw + rsz]
pc = 0
while pc < len(code):
    got = False
    for ins in md.disasm(code[pc:pc + 0x4000], s + pc):
        got = True
        for i, op in enumerate(ins.operands):
            hit = (op.type == x86.X86_OP_MEM and (op.mem.disp & 0xffffffff) in targets) or \
                  (op.type == x86.X86_OP_IMM and (op.imm & 0xffffffff) in targets)
            if hit:
                w = "W" if (i == 0 and op.type == x86.X86_OP_MEM and ins.mnemonic not in ("cmp", "test", "push")) else " "
                print("%08x %s %s %s" % (ins.address, w, ins.mnemonic, ins.op_str))
        pc = ins.address + ins.size - s
    if not got:
        pc += 1
