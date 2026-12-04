#!/usr/bin/env python3
"""Stage 38 corpus counts for the VP pins (pins-vp.md). Read-only.
usage: vp_corpus.py <CWG2DATA root>   (e.g. iso/CWG2DATA)
Fields (docs/formats/mhx.md): 7 owner, 8 list8 "a,b", 18 list18 "x,y". .SCF VP= pair."""
import sys, glob, os, collections
root = sys.argv[1]
c = collections.Counter()
vals = collections.Counter()
asym = []
per_scn_init = []
for p in sorted(glob.glob(os.path.join(root, "SCENARIO", "*.MHX"))):
    vp_hexes = 0
    held = [0, 0]
    for line in open(p, encoding="latin-1"):
        f = line.rstrip("\r\n").split("\t")
        if len(f) < 19 or not f[0].strip().lstrip("-").isdigit():
            continue
        l8 = [int(x) for x in f[8].split(",") if x != ""][:2]
        l18 = [int(x) for x in f[18].split(",") if x != ""][:2]
        owner = int(f[7])
        if l18[0] + l18[1] != 0:
            c["f18 hexes"] += 1
            continue
        if l8 == [0, 0]:
            continue
        c["non-f18 hexes with list8 != 0,0"] += 1
        vp_hexes += 1
        if l8[0] + l8[1] <= 0:
            c["non-f18, list8 sum <= 0 (accrual/drift skip; melee counter path)"] += 1
        if min(l8) < 0:
            c["non-f18, a negative slot"] += 1
        if (l8[0] == 0) != (l8[1] == 0):
            c["non-f18, exactly one slot zero"] += 1
        elif l8[0] != l8[1]:
            c["non-f18, both nonzero and unequal"] += 1
        if max(l8) > 100:
            c["non-f18, a slot > 100"] += 1
        c["owner field 7 = %d" % owner] += 1
        for v in l8:
            vals[v] += 1
        if owner in (0, 1):
            held[owner] += l8[owner]
    if vp_hexes:
        c["scenarios with a non-f18 VP hex"] += 1
    per_scn_init.append((os.path.basename(p), vp_hexes, held))
scf = collections.Counter()
for p in sorted(glob.glob(os.path.join(root, "SCENARIO", "*.SCF"))):
    for line in open(p, encoding="latin-1"):
        if line.upper().startswith("VP="):
            a, b = [int(x) for x in line.strip()[3:].split(",")]
            scf["SCF files"] += 1
            scf["VP= nonzero"] += (a, b) != (0, 0)
            scf["VP= both nonzero"] += a != 0 and b != 0
for k, v in sorted(c.items()):
    print("%-70s %d" % (k, v))
print("list8 value histogram (non-f18 VP hexes):", sorted(vals.items()))
for k, v in sorted(scf.items()):
    print("%-70s %d" % (k, v))
top = sorted(per_scn_init, key=lambda t: -(t[2][0] + t[2][1]))[:5]
print("largest per-half accrual at load ownership (file, VP hexes, [held0, held1]):", top)
bull = [t for t in per_scn_init if t[0] == "BULL1.MHX"]
print("BULL1:", bull)

# Field 20 (cell +0xa4, the melee attack counter 0045a7b0 increments; loader case 0x14, 41420a).
f20 = collections.Counter()
f20_l8 = collections.Counter()
for p in sorted(glob.glob(os.path.join(root, "SCENARIO", "*.MHX"))):
    for line in open(p, encoding="latin-1"):
        f = line.rstrip("\r\n").split("\t")
        if len(f) < 21 or not f[0].strip().lstrip("-").isdigit():
            continue
        v = int(f[20])
        f20[v] += 1
        if v:
            l8 = tuple(int(x) for x in f[8].split(",") if x != "")[:2]
            l18 = tuple(int(x) for x in f[18].split(",") if x != "")[:2]
            f20_l8[(v, l8, l18)] += 1
print("field 20 histogram:", sorted(f20.items()))
print("field 20 != 0 by (f20, list8, list18):", sorted(f20_l8.items()))
