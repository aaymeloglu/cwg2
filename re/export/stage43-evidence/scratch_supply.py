#!/usr/bin/env python3
"""Stage 43 (#210): the per-attack captured-supply counters in the oracle's scratch dumps.

Reads the HARDEE1 dyntrace session's scratch dumps (0x6026a0..0x6026dc, bulk-zeroed by CR 1 setup at
496142..496166) and rosters, prints [0x6026cc] (the report's Supply cell, Attacker column) and [0x6026d0]
(Defender column) after each attack, and checks a5's value against 00494750's supply arm:
    v = trunc(W.Supply Cost x men x count / W.Full Supply)   (bytes 494797..4947a5)
The scratch dumps sit in the gitignored re/extracted/ (not re/dumps/); run from the root checkout:
    python3 <worktree>/re/export/stage43-evidence/scratch_supply.py [root]
"""
import struct
import sys

root = sys.argv[1] if len(sys.argv) > 1 else "."
d = root + "/re/extracted/dyntrace-oracle-w3/"
labels = ["20260731T105448_baseline", "20260731T105605_after-attack-1", "20260731T105725_after-attack-2",
          "20260731T105914_after-attack-3", "20260731T110030_after-attack-4", "20260731T110132_after-attack-5"]


def scratch(lbl):
    b = open(d + lbl + ".scratch.bin", "rb").read()
    v = struct.unpack("<%di" % (len(b) // 4), b)
    return v[0x2c // 4], v[0x30 // 4]  # 0x6026cc, 0x6026d0


def unit(lbl, idx):
    b = open(d + lbl + ".roster.bin", "rb").read()[idx * 0xf8:(idx + 1) * 0xf8]
    g = lambda o: struct.unpack_from("<i", b, o)[0]
    return dict(weapon=g(0x68), supply=g(0x9c), side=g(0xb4), men=g(0xbc), hex=g(0x8c))


def weapon_row(idx):
    rows = open(root + "/iso/CWG2DATA/SPREAD/WEAPON.TXT", encoding="latin-1").read().splitlines()
    num = [r.split("\t") for r in rows[1:] if r.split("\t")[0].strip().lstrip("-").isdigit()]
    c = num[idx]  # g_WeaponTable index = the numeric rows in file order
    return c[3].strip(), int(c[8]), int(c[9])  # name, Full Supply (+0x68), Supply Cost (+0x6c)


for k, lbl in enumerate(labels):
    print(lbl, "6026cc/6026d0 =", scratch(lbl))

# a5: defender roster record 38 (Hall's Bde, side 1) retreats 6959 -> 6958; slot outcome 1 (combo +0x10).
before, after = unit(labels[4], 38), unit(labels[5], 38)
name, full, cost = weapon_row(after["weapon"])
count = 2 if before["supply"] - 1 > 2 else before["supply"] - 1  # after the exchange's -1 (498ee4..498ef7)
v = cost * after["men"] * count // full
print("a5 defender:", name, "Full Supply", full, "Supply Cost", cost, "men", after["men"], "supply",
      before["supply"], "->", after["supply"], "count", count, "-> v =", v)
assert v == scratch(labels[5])[0] == 552, v
# The alternatives the dump rules out.
assert cost * before["men"] * count // full != 552  # men before the exchange's casualties (768 -> 576)
assert round(cost * after["men"] * count / full) != 552  # rounding instead of truncation (553)
print("ok: a5's 552 is trunc(3 x 737 x 2 / 8); a1-a4 are 0 although each attacker paid 1 supply")
