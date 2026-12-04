#!/usr/bin/env python3
"""Byte-pattern scan of .text: every `push imm32` (68 xx 03 00 00) of a phase id 0x3a0..0x3ef followed
within 24 bytes by `call rel32` to state_ChangePhase 0x43cce0. (bytes)
usage: phase_sites.py [PHASE_HEX...]"""
import sys, struct, re
sys.path.insert(0, "/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence")
from disasm import data, secs
want = {int(a, 16) for a in sys.argv[1:]}
for name, va, vsz, raw, rsz in secs:
    if name != ".text": continue
    for m in re.finditer(rb"\x68(.)\x03\x00\x00", data[raw:raw+rsz], re.S):
        v = 0x300 | m.group(1)[0]
        if not (0x3a0 <= v <= 0x3ef) or (want and v not in want): continue
        p = raw + m.start()
        for k in range(p+5, p+29):
            if data[k] == 0xe8:
                tgt = va + (k - raw) + 5 + struct.unpack_from("<i", data, k+1)[0]
                if tgt == 0x43cce0:
                    print("%08x push %#x -> call state_ChangePhase @%08x" % (va + m.start(), v, va + k - raw)); break
