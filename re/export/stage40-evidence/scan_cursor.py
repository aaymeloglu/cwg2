#!/usr/bin/env python3
"""Stage 40: table-field accesses that a plain displacement scan misses, through a register that holds the table
pointer plus a constant (a loop cursor such as 004ae0a0's `ecx = [0x7d0fc4] + 0xa0`, then `[ecx + 0x40]`).

Per linear run inside each function, track registers holding `table + K (mod stride)`:
  mov r,[TBL] -> K=0;  add r,[TBL] -> K=0 (an index already scaled by the stride);  mov r,r2 -> K2;
  add/sub r,imm -> K +/- imm;  lea r,[r2 + ... + imm] -> K2 + imm;  add r,r3 (untracked) -> K kept
  (assumes r3 is a multiple of the stride);  any other write to r -> untracked.
A memory operand [r + ... + disp] with r tracked is a hit when (K + disp) mod stride is a requested field.
Also reports a hit when r holds TBL+K and the operand has an index register (base+index*s+disp).
Heuristic (no CFG): a cursor set before a branch target is lost at the target unless re-derived; read the
listed functions' loops by hand. Self-test: `scan_cursor.py org e0 e4` must list 004ae0a0's 4ae152/4ae15b.
usage: scan_cursor.py {org|unit|leader|neworg|newldr} field [field ...]   (hex)"""
import sys, bisect
TBL = {"org": (0x7d0fc4, 0xe8), "unit": (0x7d0fc0, 0xf8), "leader": (0x7d0d04, 0xa0),
       "neworg": (0x516f48, 0xe8), "newldr": (0x517a64, 0xa0)}
which, fields = sys.argv[1], {int(a, 16) for a in sys.argv[2:]}
sys.argv = sys.argv[:1]
exec(open("/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py").read().split("if __name__")[0])
from capstone import x86
md.detail = True
tbl, stride = TBL[which]
fstarts = sorted(int(l.split()[0], 16) for l in open("/Users/aaymeloglu/git/cwg2/re/functions.txt"))
def fn(a): return fstarts[bisect.bisect_right(fstarts, a) - 1]
RO = {"cmp", "test", "push", "fild", "fld", "fcomp", "fcom", "fiadd", "fimul", "fidiv", "fisub"}
n, s, vsz, raw, rsz = secs[0]
code = data[raw:raw + rsz]
def full(r):  # canonical 32-bit register id
    return {x86.X86_REG_AX: x86.X86_REG_EAX, x86.X86_REG_AL: x86.X86_REG_EAX, x86.X86_REG_AH: x86.X86_REG_EAX,
            x86.X86_REG_CX: x86.X86_REG_ECX, x86.X86_REG_CL: x86.X86_REG_ECX, x86.X86_REG_DX: x86.X86_REG_EDX,
            x86.X86_REG_DL: x86.X86_REG_EDX, x86.X86_REG_BX: x86.X86_REG_EBX, x86.X86_REG_BL: x86.X86_REG_EBX}.get(r, r)
pc, cur, curf = 0, {}, None
while pc < len(code):
    got = False
    for ins in md.disasm(code[pc:pc + 0x4000], s + pc):
        got = True
        pc = ins.address + ins.size - s
        f = fn(ins.address)
        if f != curf: cur, curf = {}, f
        ops = ins.operands
        # 1. report
        for i, op in enumerate(ops):
            if op.type != x86.X86_OP_MEM: continue
            b, ix, d = full(op.mem.base), full(op.mem.index), op.mem.disp
            for r in (b, ix):
                if r in cur and r != 0 and ((cur[r] + d) % stride) in fields:
                    if (op.mem.base == 0 and op.mem.index == 0): continue
                    k = "L" if ins.mnemonic == "lea" else ("W" if i == 0 and ins.mnemonic not in RO else "R")
                    print("%08x %08x %s +0x%02x %s %s" % (f, ins.address, k, (cur[r] + d) % stride, ins.mnemonic, ins.op_str))
                    break
        # 2. update cursor state
        if not ops or ops[0].type != x86.X86_OP_REG:
            if ins.mnemonic == "call": cur = {k: v for k, v in cur.items() if k in (x86.X86_REG_EBX, x86.X86_REG_ESI, x86.X86_REG_EDI, x86.X86_REG_EBP)}
            continue
        dst = full(ops[0].reg)
        m = ins.mnemonic
        src = ops[1] if len(ops) > 1 else None
        absm = lambda o: o is not None and o.type == x86.X86_OP_MEM and o.mem.base == 0 and o.mem.index == 0 and (o.mem.disp & 0xffffffff) == tbl
        if m == "mov" and absm(src): cur[dst] = 0
        elif m == "add" and absm(src): cur[dst] = 0
        elif m == "mov" and src is not None and src.type == x86.X86_OP_REG and full(src.reg) in cur: cur[dst] = cur[full(src.reg)]
        elif m in ("add", "sub") and dst in cur and src is not None and src.type == x86.X86_OP_IMM:
            cur[dst] = (cur[dst] + (src.imm if m == "add" else -src.imm)) % stride
        elif m == "add" and dst in cur and src is not None and src.type == x86.X86_OP_REG: pass
        elif m == "lea" and src.mem.base and full(src.mem.base) in cur:
            cur[dst] = (cur[full(src.mem.base)] + src.mem.disp) % stride
        elif m in ("cmp", "test", "push"): pass
        else: cur.pop(dst, None)
    if not got:
        pc += 1; cur = {}
