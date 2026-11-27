#!/usr/bin/env python3
"""#97 executable check: recompute the after-combat report's Firepower terms from the dyntrace-oracle-w3
roster dumps and compare with the dumped globals 0x6026ac/b0 (before) and 0x6026b4/b8 (after).
term(slot) = round(00465a20(unit) * 0.01); 00465a20 = min(9999, round(S' * W * base)).
Read-only. usage: python3 fp_row_check.py"""
import glob, struct, math, os
ROOT = "/Users/aaymeloglu/git/cwg2"
E = ROOT + "/re/extracted/dyntrace-oracle-w3/"
def rha(x): return int(math.floor(x + 0.5)) if x >= 0 else -int(math.floor(-x + 0.5))  # 00475250
def rows(path):
    out = []
    for line in open(path, encoding="latin-1"):
        c = line.rstrip("\r\n").split("\t")
        if c and c[0].strip().isdigit(): out.append(c)
    return out
W = rows(ROOT + "/iso/CWG2DATA/SPREAD/WEAPON.TXT"); U = rows(ROOT + "/iso/CWG2DATA/SPREAD/UNITTYPE.TXT")
def i32(b, o): return struct.unpack_from("<i", b, o)[0]
def est(r, u):
    o = u * 0xf8
    if i32(r, o + 0x9c) == 0: return 0, "supply0"
    s7, s8, s9, men = i32(r, o + 0x74), i32(r, o + 0x78), i32(r, o + 0x7c), i32(r, o + 0xbc)
    w = W[i32(r, o + 0x68)]; power, rng = int(w[5]), int(w[17] or 0)
    cls = int(U[i32(r, o + 0x60)][2]); form = i32(r, o + 0xb0)
    f = lambda x: (x + (100.0 - x) * 0.25) * 0.01
    s = rha(f(s7) * f(s8) * men)
    if men > 0 and s < 1: s = 1
    if rng > 1: s = rha(s * (1 / 9.0))
    if cls == 5 and form == 1: s = rha(s * 0.8)
    wt = power if rng > 1 else power * 0.01
    v = min(9999, rha(s * wt * (s9 + 210.0) * 0.01))
    return v, "men=%d s7=%d s8=%d s9=%d P=%d R=%d cls=%d out=%d" % (men, s7, s8, s9, power, rng, cls, i32(r, o + 0xac))
dumps = sorted(glob.glob(E + "*.scratch.bin"))
prev = None
for sc in dumps:
    pre = sc[:-len(".scratch.bin")]; lab = os.path.basename(pre)
    r = open(pre + ".roster.bin", "rb").read(); s = open(sc, "rb").read(); c = open(pre + ".combo.bin", "rb").read()
    if prev is not None and "baseline" not in lab:
        nd, na = i32(c, 0x48), i32(c, 0x4c)
        ds = [i32(c, 4 * k) for k in range(nd)]; As = [i32(c, 8 + 4 * k) for k in range(na)]
        print("==", lab, "def slots", ds, "att slots", As)
        print("  dumped: before att/def = %d/%d  after att/def = %d/%d  -> row %d / %d" %
              (i32(s, 0xc), i32(s, 0x10), i32(s, 0x14), i32(s, 0x18), i32(s, 0x14) - i32(s, 0xc), i32(s, 0x18) - i32(s, 0x10)))
        for name, slots in (("att", As), ("def", ds)):
            b = [est(prev, u) for u in slots]; a = [est(r, u) for u in slots]
            print("  %s computed: before(prev roster) sum=%d  after(this roster) sum=%d" %
                  (name, sum(rha(x[0] * 0.01) for x in b), sum(rha(x[0] * 0.01) for x in a)))
            for u, x, y in zip(slots, b, a): print("     unit %d before %s | %s\n             after  %s | %s" % (u, x[0], x[1], y[0], y[1]))
    prev = r
