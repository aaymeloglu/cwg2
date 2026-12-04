#!/usr/bin/env python3
"""Stage 40 (#140): roster +0xd4 (the per-unit combat counter) and +0xcc (defenses this turn) in the recorded
HARDEE1 oracle dumps re/dumps/dyntrace-oracle-w3, against the .UDT f26 seed. Prints every unit whose +0xd4 is
non-zero in any dump, and every step (seed -> a1 -> ... -> a5) where it changes, with +0xbc men, +0x8c hex and
+0xac outcome alongside. Read-only.
usage: dump_d4.py"""
import glob, os, struct
D = "/Users/aaymeloglu/git/cwg2/re/dumps/dyntrace-oracle-w3"
U = "/Users/aaymeloglu/git/cwg2/iso/CWG2DATA/SCENARIO/HARDEE1.UDT"
seed = {}
for line in open(U, encoding="latin-1"):
    f = line.rstrip("\r\n").split("\t")
    if f and f[0].isdigit(): seed[int(f[0])] = int(f[26])
dumps = sorted(glob.glob(D + "/*.roster.bin"))
snap = []
for p in dumps:
    d = open(p, "rb").read()
    n = 49
    recs = {}
    for r in range(n):
        g = lambda o: struct.unpack_from("<i", d, r * 0xf8 + o)[0]
        recs[g(0)] = dict(d4=g(0xd4), cc=g(0xcc), men=g(0xbc), hex=g(0x8c), ac=g(0xac), side=g(0x8))
    snap.append((os.path.basename(p).split("_", 1)[1].split(".")[0], recs))
print("f26 seed histogram:", {v: list(seed.values()).count(v) for v in set(seed.values())})
ids = sorted({i for _, r in snap for i in r if r[i]["d4"] != 0})
for i in ids:
    prev, line = seed.get(i), [f"{i}: seed {seed.get(i)}"]
    for lab, r in snap:
        x = r.get(i)
        if x is None: line.append(f"{lab}: gone"); continue
        mark = "*" if x["d4"] != prev else " "
        line.append(f"{lab}{mark} d4={x['d4']} cc={x['cc']} men={x['men']} hex={x['hex']} ac={x['ac']}")
        prev = x["d4"]
    print("\n   ".join(line))
