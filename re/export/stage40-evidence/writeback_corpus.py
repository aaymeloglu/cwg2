#!/usr/bin/env python3
"""Stage 40 pins-writeback.md: corpus facts for the battle-end write-back (004adf70 / 004ae1d0 / 004ae0a0).
Read-only. Stems = every battle named in a CAMPAIGN/*.BTL (current-battle column and every next-battle
column) that has SCENARIO/<stem>.UDT.

Part 1 (census, per stem, then totals):
  - .SCF level= ([0x4ec18c]) distribution;
  - .UDT: rows; permanently off-board (hex 99999, arrival 0; the port drops them at build);
    reinforcements (arrival > 0); f26 (+0xd4) value histogram; orgs named by >1 unit (field 1);
    units whose org (field 1) is missing from the .ORG; units by org level;
  - .ORG: f23 (+0xe0) and f24 (+0xe4) histograms; f5 commander 99999; f5, f18 and f19 pool ids not in .LDR;
  - .LDR: f15 (+0x94) and f16 (+0x98) histograms.
Part 2 (an executable model of the write-back on an UNPLAYED battle: men = .UDT f20, counter = f26, no deletes):
  004ae1d0 per unit in file order: org f23 <- f26, f24 <- 1, f14 <- f20 (last writer wins);
  then, in org file order, for brigades (level 2) when level= is 3, 004ae0a0: over orgs with f17 == brigade
  id and level 3, f13 = sum f13, f14 = sum f14, f23 = round-half-away(mean f23) (00475250, ROUND below), f24 = any f24; skipped when the brigade has no such org.
  Prints, per stem, how many orgs change f14 / f23 / f24 and how many brigades change f13/f14/f23.
  Minted leaders do not exist in an unplayed battle, so the vacate pass is a no-op and is not modelled.
usage: writeback_corpus.py [--model] [stem ...]   (default: all campaign stems, census only)"""
import sys, os, glob, collections
R = "/Users/aaymeloglu/git/cwg2/iso/CWG2DATA"
S = R + "/SCENARIO"

def rows(stem, ext):
    out = []
    p = os.path.join(S, stem.upper() + "." + ext)
    if not os.path.exists(p): return None
    for line in open(p, encoding="latin-1"):
        f = line.rstrip("\r\n").split("\t")
        if not f or not f[0].strip().lstrip("-").isdigit(): continue
        out.append(f)
    return out

def ival(f, k, d=0):
    try: return int(f[k])
    except (IndexError, ValueError): return d

def scf_level(stem):
    p = os.path.join(S, stem.upper() + ".SCF")
    if not os.path.exists(p): return None
    for line in open(p, encoding="latin-1"):
        if line.lower().startswith("level="):
            return int(line.split("=", 1)[1].strip() or 0)
    return None

def campaign_stems():
    stems = []
    for btl in sorted(glob.glob(R + "/CAMPAIGN/*.BTL")):
        for line in open(btl, encoding="latin-1"):
            f = line.rstrip("\r\n").split("\t")
            if not f or f[0].startswith("#") or f[0].startswith("Current"): continue
            for k in [0] + list(range(1, len(f), 2)):
                s = f[k].strip() if k < len(f) else ""
                if s and s != "99999" and s.upper() not in (x.upper() for x in stems) \
                        and os.path.exists(os.path.join(S, s.upper() + ".UDT")):
                    stems.append(s)
    return stems

# ROUND: combat_DrlRoundToInt 00475250: +0.5 when x >= 0 else -0.5 ([0x4ea3f0] = 0.5), then __ftol (truncate).
# The port's roundHalfAway (rules/combat_basics.h). Means here are never negative.
def ROUND(x):
    import math
    return int(math.floor(x + 0.5)) if x >= 0 else -int(math.floor(-x + 0.5))

def model(stem, level):
    org = rows(stem, "ORG"); udt = rows(stem, "UDT")
    O = [dict(id=ival(r, 0), f13=ival(r, 13), f14=ival(r, 14), f17=ival(r, 17), lvl=ival(r, 20),
              f23=ival(r, 23), f24=ival(r, 24)) for r in org]
    base = [dict(o) for o in O]
    idx = {}
    for i, o in enumerate(O): idx[o["id"]] = i          # 00408b70: last match wins
    for u in udt:
        i = idx.get(ival(u, 1))
        if i is None: continue
        O[i]["f23"] = ival(u, 26); O[i]["f24"] = 1; O[i]["f14"] = ival(u, 20)
    brig_changed = collections.Counter()
    if level == 3:
        for b in O:
            if b["lvl"] != 2: continue
            regs = [o for o in O if o["f17"] == b["id"] and o["lvl"] == 3]
            if not regs: continue
            old = dict(b)
            b["f13"] = sum(o["f13"] for o in regs); b["f14"] = sum(o["f14"] for o in regs)
            b["f24"] = 1 if any(o["f24"] for o in regs) else 0
            b["f23"] = ROUND(sum(o["f23"] for o in regs) / len(regs))
            for k in ("f13", "f14", "f23", "f24"):
                if b[k] != old[k]: brig_changed[k] += 1
    ch = collections.Counter()
    for a, o in zip(base, O):
        for k in ("f13", "f14", "f23", "f24"):
            if a[k] != o[k]: ch[k] += 1
    return ch, brig_changed

def main():
    args = sys.argv[1:]
    do_model = "--model" in args
    stems = [a for a in args if not a.startswith("--")] or campaign_stems()
    tot = collections.Counter(); hist = collections.defaultdict(collections.Counter)
    for s in stems:
        org, udt, ldr = rows(s, "ORG"), rows(s, "UDT"), rows(s, "LDR")
        if org is None or udt is None or ldr is None:
            print(f"{s}: missing file"); continue
        lvl = scf_level(s); hist["level"][lvl] += 1
        oid = {}
        for i, r in enumerate(org): oid[ival(r, 0)] = r
        lid = {ival(r, 0) for r in ldr}
        per_org = collections.Counter(ival(u, 1) for u in udt)
        shared = sum(1 for k, v in per_org.items() if v > 1)
        offb = sum(1 for u in udt if ival(u, 12) == 99999 and ival(u, 13) == 0)
        reinf = sum(1 for u in udt if ival(u, 13) != 0)
        noorg = sum(1 for u in udt if ival(u, 1) not in oid)
        for u in udt:
            hist["udt f26"][ival(u, 26)] += 1
            o = oid.get(ival(u, 1)); hist[f"unit org level (scf level {lvl})"][ival(o, 20) if o else None] += 1
        for r in org:
            hist["org f23"][ival(r, 23)] += 1; hist["org f24"][ival(r, 24)] += 1
        vac = sum(1 for r in org if ival(r, 5) == 99999)
        unres = sum(1 for r in org if ival(r, 5) != 99999 and ival(r, 5) not in lid)
        f18_unres = sum(1 for r in org if ival(r, 18) != 99999 and ival(r, 18) not in lid)
        pool_unres = sum(1 for r in org for x in (r[19].replace('"', "").split(",") if len(r) > 19 else [])
                         if x.strip() and int(x) != 99999 and int(x) not in lid)
        for r in ldr:
            hist["ldr f15"][ival(r, 15)] += 1; hist["ldr f16"][ival(r, 16)] += 1
        tot.update(units=len(udt), orgs=len(org), leaders=len(ldr), shared=shared, offboard=offb,
                   reinf=reinf, noorg=noorg, vacant=vac, unresolved_cmdr=unres,
                   unresolved_f18=f18_unres, unresolved_pool=pool_unres, stems=1)
        line = (f"{s:10s} lvl={lvl} units={len(udt):3d} offboard={offb} reinf={reinf:2d} "
                f"orgs-with->1-unit={shared} unit-org-missing={noorg} cmdr-vacant={vac} cmdr-unresolved={unres}")
        if do_model:
            ch, bch = model(s, lvl)
            line += f" | model: orgs changed {dict(ch)} brigades changed {dict(bch)}"
        print(line)
    print("TOTAL", dict(tot))
    for k in sorted(hist, key=str):
        print(f"  {k}: {dict(sorted(hist[k].items(), key=lambda kv: (kv[0] is None, kv[0])))}")

main()
