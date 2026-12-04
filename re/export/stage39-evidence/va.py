#!/usr/bin/env python3
"""Read data at a VA of Cwg2.exe (read-only). Reuses disasm.py's section map.
usage: va.py s VA...        C strings at each VA
       va.py d VA [n]       n int32 dwords (default 4)
       va.py f VA [n]       n float64 doubles (default 1)
       va.py g VA [n]       n float32 (default 1)
"""
import sys, struct
sys.path.insert(0, "/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence")
from disasm import data, off
cmd, *rest = sys.argv[1:]
if cmd == "s":
    for a in rest:
        o = off(int(a, 16)); e = data.index(b"\0", o)
        print("%s %r" % (a, data[o:e].decode("latin1")))
else:
    va = int(rest[0], 16); n = int(rest[1]) if len(rest) > 1 else (4 if cmd == "d" else 1)
    fmt, sz = {"d": ("<i", 4), "f": ("<d", 8), "g": ("<f", 4)}[cmd]
    for i in range(n):
        print("%08x %r" % (va + i*sz, struct.unpack_from(fmt, data, off(va) + i*sz)[0]))
