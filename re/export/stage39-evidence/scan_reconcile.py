#!/usr/bin/env python3
"""Reconcile (pins-sweep): every raw little-endian dword in .text whose value lies in a range vs the linear-sweep hits.
Prints raw hit addresses the sweep did not decode (candidate desync misses). usage: reconcile.py sweep.txt lo:hi ..."""
import sys, struct
sweepf, args = sys.argv[1], sys.argv[2:]
sys.argv = sys.argv[:1]
exec(open("/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py").read().split("if __name__")[0])
rng = [tuple(int(x, 16) for x in a.split(":")) for a in args]
n, s, vsz, raw, rsz = secs[0]
code = data[raw:raw + rsz]
sweep = [int(l.split()[1], 16) for l in open(sweepf)]
rawhits = []
for i in range(len(code) - 3):
    v = struct.unpack_from("<I", code, i)[0]
    if any(lo <= v < hi for lo, hi in rng):
        rawhits.append((s + i, v))
print("raw dword hits:", len(rawhits), "sweep instr hits:", len(sweep))
for a, v in rawhits:
    if not any(0 <= a - b < 12 for b in sweep):
        print("UNMATCHED raw %08x value %08x" % (a, v))
