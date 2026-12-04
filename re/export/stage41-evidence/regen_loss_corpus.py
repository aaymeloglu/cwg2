#!/usr/bin/env python3
"""Stage 41 pins-gaps.md §1.8: the f13/f14 growth (004aae70) sees for a unit that took no casualties. Read-only.

004ae1d0 writes the unit's men (+0xbc) into its org's f14 (+0x8c); growth's loss is
100 - round(f14 / f13 * 100) (pins-interlude §3.4). An unhurt unit has men = its .UDT f20, so its loss is
100 - round(f20 / f13 * 100) against the org's f13 as the load left it:
  battle 1    f13 is the .ORG file's (writeback-era census: 15,929 of 15,935 units have f20 == f13);
  battle 2+   the reload's merge refreshes f13/f14 from the next file for orgs in it (update arm), then
              regeneration (004acd40, every brigade, every reload, whatever the scale) redraws each regiment's
              f13 around round(b.f13 / n) with spread round(b.f13 / n * D[side]) (pins-reload §5 step 7).
              004ad3b0 copies no men to the unit, so a regiment-scale unit keeps its .UDT f20.
Model: reload_corpus.py's cumulative canonical paths (merged tables, no write-back), regeneration with the CRT
LCG seeded SEED (several seeds), then for battle k >= 2 every unit whose f1 org (last match) is a regiment or a
brigade: the loss an unhurt unit would show, binned. Also the brigade aggregate (004ae0a0, level 3 only):
sum f20 over its regiments' units vs sum f13 of its regiments.
usage: regen_loss_corpus.py [SEED ...]   (default seeds 1 2 3)
"""
import os, sys, collections

HERE = os.path.dirname(os.path.abspath(__file__))
RC = os.path.join(HERE, "..", "stage40-evidence", "reload_corpus.py")
_my_argv, sys.argv = sys.argv, [sys.argv[0]]
exec(open(RC).read().split('if __name__ == "__main__":')[0])
sys.argv = _my_argv


def men_by_unit(stem):
    return [(fi(f, 1), fi(f, 20)) for f in (data_rows(stem, "UDT") or [])]


def bins(loss):
    if loss < 0: return "loss<0 (gain)"
    if loss == 0: return "loss 0"
    if loss <= 20: return "loss 1..20"
    if loss <= 40: return "loss 21..40 (f10 -1)"
    return "loss >40 (f10 -2)"


def run(seed):
    g = campaign_graph()
    C = collections.defaultdict(collections.Counter)
    for (btl, side), (fb, edges, path) in sorted(g.items()):
        o, l, _ = load(path[0])
        db = DB(o, l)
        crt = Crt(seed)
        for nxt in path[1:]:
            st = collections.Counter()
            if step(db, nxt, side, st, crt) is None:
                break
            scale = atoi(scf(nxt)["level"][0])
            last = {}
            for k, r in enumerate(db.orgs): last[r["id"]] = k
            for org_id, men in men_by_unit(nxt):
                k = last.get(org_id)
                if k is None: continue
                r = db.orgs[k]
                key = "scale %d, unit on level %d" % (scale, r["level"])
                if r["f13"] <= 0:
                    C[key]["f13 <= 0"] += 1
                    continue
                C[key][bins(100 - rnd(men / r["f13"] * 100))] += 1
    return C


def main():
    seeds = [int(a) for a in sys.argv[1:]] or [1, 2, 3]
    for seed in seeds:
        C = run(seed)
        print("== seed %d: canonical-path battles 2+, an unhurt unit's loss against its org's f13" % seed)
        for key in sorted(C):
            tot = sum(C[key].values())
            print("  %-28s %6d units: %s" % (key, tot, ", ".join("%s %d" % kv for kv in sorted(C[key].items()))))


if __name__ == "__main__":
    main()
