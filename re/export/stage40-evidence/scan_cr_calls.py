#!/usr/bin/env python3
"""Stage 40 (#140): every `call 0x492130` (combat_DrlDoCombatRule) in .text with the immediate pushed as its
first argument (the last push before the call), so CR 0xf (+0xd4 += 1, 'NUM_OF_OFFENSES') call sites can be
listed. Prints function start, call address, and the pushes seen in the 8 instructions before. Read-only.
usage: [TARGET=0x496e00] scan_cr_calls.py [rule-hex ...]   (default target 0x492130, all rules)"""
import sys, bisect
import os
TARGET = os.environ.get("TARGET", "0x492130")
want = {int(a, 16) for a in sys.argv[1:]}
sys.argv = sys.argv[:1]
exec(open("/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py").read().split("if __name__")[0])
fstarts = sorted(int(l.split()[0], 16) for l in open("/Users/aaymeloglu/git/cwg2/re/functions.txt"))
def fn(a): return fstarts[bisect.bisect_right(fstarts, a) - 1]
n, s, vsz, raw, rsz = secs[0]
code = data[raw:raw + rsz]
pc, window = 0, []
while pc < len(code):
    got = False
    for ins in md.disasm(code[pc:pc + 0x4000], s + pc):
        got = True
        window = (window + [ins])[-8:]
        if ins.mnemonic == "call" and ins.op_str == TARGET:
            pushes = [w for w in window[:-1] if w.mnemonic == "push"]
            first = pushes[-1].op_str if pushes else "?"
            try: fv = int(first, 16)
            except ValueError: fv = None
            if not want or fv in want:
                print("%08x %08x rule=%s  pushes: %s" % (fn(ins.address), ins.address, first,
                      " | ".join(p.op_str for p in pushes)))
        pc = ins.address + ins.size - s
    if not got:
        pc += 1; window = []
