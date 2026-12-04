#!/usr/bin/env python3
"""Map g_ResourceStringCache (0x5e0ab0) addresses to RT_STRING ids, from the `push slot; push id;
call 0x41cb10` pairs in 0041a570 (bytes), then print each string via rsrc_string.py.
usage: string_slot.py ADDR...   (e.g. 5e1238)"""
import sys, subprocess, re
sys.path.insert(0, "/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence")
from disasm import data, off, md
o = off(0x41a570)
pushes, slot2id = [], {}
for ins in md.disasm(data[o:o+0x8000], 0x41a570):
    if ins.mnemonic == "push" and re.fullmatch(r"(0x)?[0-9a-f]+", ins.op_str):
        pushes.append(int(ins.op_str, 0))
    elif ins.mnemonic == "call" and ins.op_str == "0x41cb10" and len(pushes) >= 2:
        slot2id[pushes[-2]] = pushes[-1]; pushes = []
    elif ins.mnemonic == "ret":
        break
for a in sys.argv[1:]:
    slot = (int(a, 16) - 0x5e0ab0) // 4
    rid = slot2id.get(slot)
    s = subprocess.run([sys.executable, "/Users/aaymeloglu/git/cwg2/re/export/stage38-evidence/rsrc_string.py", str(rid)],
                       capture_output=True, text=True).stdout.strip() if rid is not None else "?"
    print("%s slot %d id %s: %s" % (a, slot, rid, s))
