#!/usr/bin/env python3
"""#368: is 00427f50 reachable in a battle? Census of the combat-rule numbers the binary passes.

00427f50's ten call sites: Combat.c (00425a30, 00425c30, 00426c90, 00426d90, reached only through
combat_DoCombatRule 00422210), the legacy move 00460550 and corp.c 004b1320 (both under 0045f350),
and four DRL rule handlers: combat_DrlDoCombatRule 00492130 cases 6 (00494350), 0xb (004936e0),
0x1f (00492c90) and 0x20 (00492bc0). This lists the rule literal at every call to 00492130 and to
the defender loop 00496e00 (which forwards its first argument), decoding linearly from each
containing function's start so the instruction stream is aligned. Read-only.
usage: rule_census_368.py   (run from the root checkout; uses its disasm.py and functions.txt)"""
import struct, bisect
from collections import defaultdict
exec(open("/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py").read().split("if __name__")[0])
fstarts = sorted(int(l.split()[0], 16) for l in open("/Users/aaymeloglu/git/cwg2/re/functions.txt"))
n, s, vsz, raw, rsz = secs[0]
code = data[raw:raw + rsz]

def calls_to(target):
    for i in range(len(code) - 5):
        if code[i] == 0xE8 and (s + i + 5 + struct.unpack_from("<i", code, i + 1)[0]) & 0xFFFFFFFF == target:
            yield s + i

def first_arg(site):
    f = fstarts[bisect.bisect_right(fstarts, site) - 1]
    last = None
    for ins in md.disasm(code[f - s:site - s + 5], f):
        if ins.address == site:
            return last
        if ins.mnemonic == "push":
            last = ins.op_str
        elif ins.mnemonic == "call" or ins.mnemonic.startswith("add esp"):
            last = None
    return None

for target, name in ((0x492130, "combat_DrlDoCombatRule"), (0x496E00, "combat_DrlLoopThroughDefendersWithRule")):
    by_rule = defaultdict(list)
    for site in calls_to(target):
        by_rule[first_arg(site)].append(site)
    print("%s %08x: %d calls" % (name, target, sum(len(v) for v in by_rule.values())))
    for rule, sites in sorted(by_rule.items(), key=lambda kv: str(kv[0])):
        print("  rule %-6s x%-2d %s" % (rule, len(sites), " ".join("%08x" % a for a in sites)))
hit = [r for r in ("6", "0xb", "0x1f", "0x20")]
print("setter rules 6/0xb/0x1f/0x20 are dispatched only from inside the dead setters themselves, if at all (see above)")
