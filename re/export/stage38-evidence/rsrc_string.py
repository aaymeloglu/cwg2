#!/usr/bin/env python3
"""Print Cwg2.exe RT_STRING resource strings by id (read-only). usage: rsrc_string.py ID [ID...]"""
import sys, struct
EXE = "/Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe"
d = open(EXE, "rb").read()
pe = struct.unpack_from("<I", d, 0x3c)[0]
nsec = struct.unpack_from("<H", d, pe + 6)[0]
optsz = struct.unpack_from("<H", d, pe + 20)[0]
opt = pe + 24
rsrc_rva = struct.unpack_from("<I", d, opt + 96 + 8 * 2)[0]
secs = []
for i in range(nsec):
    o = opt + optsz + 40 * i
    vsz, va, rsz, raw = struct.unpack_from("<IIII", d, o + 8)
    secs.append((va, max(vsz, rsz), raw))
def off(rva):
    for va, sz, raw in secs:
        if va <= rva < va + sz:
            return raw + rva - va
    raise ValueError(hex(rva))
base = off(rsrc_rva)
def entries(o):
    nn, ni = struct.unpack_from("<HH", d, o + 12)
    for k in range(nn + ni):
        name, ptr = struct.unpack_from("<II", d, o + 16 + 8 * k)
        yield name, ptr
def find(o, ident):
    for name, ptr in entries(o):
        if name == ident:
            return ptr
for sid in map(int, sys.argv[1:]):
    t = find(base, 6)
    blk = find(base + (t & 0x7fffffff), sid // 16 + 1)
    lang = next(entries(base + (blk & 0x7fffffff)))[1]
    rva, size = struct.unpack_from("<II", d, base + lang)
    o = off(rva)
    for k in range(16):
        n = struct.unpack_from("<H", d, o)[0]
        s = d[o + 2:o + 2 + 2 * n].decode("utf-16-le")
        o += 2 + 2 * n
        if k == sid % 16:
            print(sid, repr(s))
