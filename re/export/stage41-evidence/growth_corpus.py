#!/usr/bin/env python3
"""Stage 41 pins-gaps.md §3: #194, a division or corps commander's growth roll count n. Read-only.

004aab80's leader loop (pins-interlude.md §3.2, bytes 4aad2d / 4aad93): for leader row i with
o = +0x88 in range and org[o].+0x64 == the leader's id,
  scale 2, o level 0 (corps):    averaged iff org[i].+0xd0 != 99999 -> round(o.f23 / 004ab390(o))
  scale 3, o level 1 (division): averaged iff org[i].+0xd0 != 99999 -> round(o.f23 / 004ab430(o))
  else raw o.f23.   n = min(value / 2, 20) (C division).
`org[i]` is indexed by the LEADER row (faithful). The probable intent is org[o] (+0x88).

Emulated (labels as in pins-gaps.md):
  +0xd0     00408b70 (decomp 408b70, lines 44-66): reset 99999 for rows < g_NumOrgs, then set on every org
            whose id equals some roster unit's .UDT f1 or f22. Rows g_NumOrgs..2999 of the campaign's
            3000-row calloc (pins-interlude §3.2, 4052e2..405308) read 0, i.e. "has a unit".
  +0x84     00408b70 org pass: the id of the LAST org naming the leader as commander, f18 or pool;
            +0x88 = the first org with that id (pins-writeback §6). The leader row an org names is the last
            row with that id. An unnamed leader cannot qualify (o must name him as commander).
  counts    004ab390(o): level-2 orgs whose corps index (+0x94, f15 by last match) is o, with +0xd0 set;
            004ab430(o): level-3 orgs whose division index (+0x9c, f16 by last match) is o, with +0xd0 set.
  f23       modelled: every org a roster unit names (f1) gets the counter c (004ae1d0); others 0, as in a
            first battle (.ORG f23 is 0 in every shipped row) or with #190 fixed. Propagation (§3.1): scale 2,
            each level-2 org adds its f23 to its division (+0x9c) and corps (+0x94); scale 3, each level-3
            org adds to its division. At scale 3 a brigade's own f23 is its regiments' mean (004ae0a0) and is
            not propagated. A 0 count divides by zero: the quotient rounds to 0 (pins-interlude §0.9).
Tables:
  first   each .BTL's first battle (the .CMP route), the stem's own files;
  stems   every campaign battle stem as a first appearance (its own files);
  chain   reload_corpus.py's cumulative canonical paths (merged tables, no write-back, no fill): battle k's
          table after the merge, with battle k's .UDT.
usage: growth_corpus.py [--detail]   (--detail: the first battles' differing commanders, by name)
"""
import os, sys, collections

HERE = os.path.dirname(os.path.abspath(__file__))
RC = os.path.join(HERE, "..", "stage40-evidence", "reload_corpus.py")
_my_argv, sys.argv = sys.argv, [sys.argv[0]]
exec(open(RC).read().split('if __name__ == "__main__":')[0])  # DB, load, step, campaign_graph, scf, data_rows, fi
sys.argv = _my_argv
DETAIL = "--detail" in sys.argv
CAP_ROWS = 3000


def units_f1_f22(stem):
    rows = data_rows(stem, "UDT") or []
    ids = set()
    for f in rows:
        ids.add(fi(f, 1))
        ids.add(fi(f, 22, NONE))
    ids.discard(NONE)
    return ids, [fi(f, 1) for f in rows]


def scale_of(stem):
    s = scf(stem)
    return atoi(s["level"][0]) if s and s.get("level") else None


def analyse(orgs, ldrs, stem, c_values=(2, 4, 8)):
    """One table: yields a record per qualifying commander."""
    scale = scale_of(stem)
    unit_ids, unit_f1 = units_f1_f22(stem)
    n_orgs = len(orgs)
    has = [o["id"] in unit_ids for o in orgs]
    last_org = {}
    first_org = {}
    for k, o in enumerate(orgs):
        last_org[o["id"]] = k
        first_org.setdefault(o["id"], k)
    last_ldr = {}
    for k, l in enumerate(ldrs):
        last_ldr[l["id"]] = k
    h84 = {}  # leader row -> org id (last naming org)
    for o in orgs:
        for L in [o["cmdr"], o["f18"]] + list(o["pool"]):
            if L != NONE and L in last_ldr:
                h84[last_ldr[L]] = o["id"]
    corps_idx = [last_org.get(o["f15"]) for o in orgs]
    div_idx = [last_org.get(o["f16"]) for o in orgs]
    f1_set = set(unit_f1)
    for i, l in enumerate(ldrs):
        if i not in h84:
            continue
        o = first_org.get(h84[i])
        if o is None or orgs[o]["cmdr"] != l["id"]:
            continue
        lvl = orgs[o]["level"]
        if scale == 2 and lvl == 0:
            members = [j for j in range(n_orgs) if orgs[j]["level"] == 2 and corps_idx[j] == o]
        elif scale == 3 and lvl == 1:
            members = [j for j in range(n_orgs) if orgs[j]["level"] == 3 and div_idx[j] == o]
        else:
            continue
        count = sum(1 for j in members if has[j])
        if i < n_orgs:
            faithful = has[i]
            where = "row<orgs"
        elif i < CAP_ROWS:
            faithful = True
            where = "zeroed row"
        else:
            faithful = None
            where = "past 3000"
        intent = has[o]
        nvals = {}
        for c in c_values:
            own = c if orgs[o]["id"] in f1_set else 0
            F = own + sum(c for j in members if orgs[j]["id"] in f1_set)
            avg = 0 if count == 0 else rnd(F / count)
            nvals[c] = (min(F // 2, 20), min(avg // 2, 20))
        yield dict(stem=stem, scale=scale, leader=l["id"], row=i, org=orgs[o]["id"], count=count,
                   members=len(members), faithful=faithful, intent=intent, where=where, n=nvals)


def summarise(label, recs):
    """Per scale: qualifying commanders; those whose formation has a unit under it this battle (count > 0,
    the only ones whose n can be non-zero under either reading); rows past the 3000-row block; and, among
    the fought ones, how often the faithful and intended readings pick a different branch, and n at c."""
    print("== %s" % label)
    for scale in (2, 3):
        R = [r for r in recs if r["scale"] == scale]
        fought = [r for r in R if r["count"] > 0 and r["faithful"] is not None]
        C = collections.Counter()
        dn = collections.defaultdict(collections.Counter)
        sums = collections.defaultdict(lambda: [0, 0])
        for r in fought:
            C["faithful " + ("avg" if r["faithful"] else "raw")] += 1
            C["intent " + ("avg" if r["intent"] else "raw")] += 1
            if r["faithful"] != r["intent"]:
                C["differ: faithful %s, intent %s" % (("avg", "raw") if r["faithful"] else ("raw", "avg"))] += 1
                for c, (raw, avg) in r["n"].items():
                    a, b = (avg, raw) if r["faithful"] else (raw, avg)
                    dn[c][a - b] += 1
                    sums[c][0] += a
                    sums[c][1] += b
        print("  scale %d: %d qualifying; %d with count > 0; %d past row 3000 (undetermined); %d in zeroed rows" %
              (scale, len(R), len(fought), sum(r["faithful"] is None for r in R),
               sum(r["where"] == "zeroed row" for r in R)))
        for k in sorted(C):
            print("    %-36s %d" % (k, C[k]))
        for c in sorted(dn):
            print("    c=%d: differing n, faithful minus intent: %s; mean faithful %.1f, intent %.1f" % (
                c, " ".join("%+d:%d" % kv for kv in sorted(dn[c].items())),
                sums[c][0] / max(1, sum(dn[c].values())), sums[c][1] / max(1, sum(dn[c].values()))))


def step_distribution(s, n, tight):
    """E[step] and P(step) for 004ab0f0's block: n draws r = rand()%100 (taken uniform), sum as pinned."""
    dist = {0: 1.0}
    for _ in range(n):
        nd = collections.defaultdict(float)
        for v, p in dist.items():
            for r in range(100):
                d = (-1 if r == 0 else 0) + (-2 if r == 1 else 0) + (1 if s < r else 0)
                nd[v + d] += p / 100
        dist = nd
    lo, hi = (-2, 3) if tight else (-3, 5)
    out = collections.defaultdict(float)
    for v, p in dist.items():
        out[max(lo, min(hi, rnd(v * 0.5)))] += p
    return sum(k * p for k, p in out.items())


def main():
    g = campaign_graph()
    first, seen = [], set()
    for (btl, side), (fb, edges, path) in sorted(g.items()):
        if fb.lower() not in seen:  # several .BTL open on the same stem
            seen.add(fb.lower())
            o, l, _ = load(fb)
            first += list(analyse(o, l, fb))
    summarise("first battles (%d distinct stems over the 17 .BTL)" % len(seen), first)
    if DETAIL:  # the differing commanders whose formation fought, with names (the worked example)
        for r in first:
            if r["count"] == 0 or r["faithful"] is None or r["faithful"] == r["intent"]:
                continue
            ldr = {fi(f, 0): f[1] for f in data_rows(r["stem"], "LDR")}
            org_rows = data_rows(r["stem"], "ORG")
            org = {fi(f, 0): f[1] for f in org_rows}
            row_i = org_rows[r["row"]] if r["row"] < len(org_rows) else None
            print("    %s scale %d: %s (row %d) commands %s; count %d of %d; org[row %d] = %s -> faithful %s, "
                  "intent %s; n(c=4) raw/avg %s" % (
                      r["stem"], r["scale"], ldr.get(r["leader"]), r["row"], org.get(r["org"]), r["count"],
                      r["members"], r["row"], (row_i[1] if row_i else "zeroed row"),
                      "avg" if r["faithful"] else "raw", "avg" if r["intent"] else "raw", r["n"][4]))
    stems = sorted({fb for (fb, e, p) in g.values()} | {n for (fb, e, p) in g.values() for _, n in e},
                   key=str.lower)
    allrecs = []
    for s in stems:
        o, l, _ = load(s)
        if o is None or l is None:
            continue
        allrecs += list(analyse(o, l, s))
    summarise("every campaign stem as a first appearance (%d stems)" % len(stems), allrecs)
    chain = []
    for (btl, side), (fb, edges, path) in sorted(g.items()):
        o, l, _ = load(path[0])
        db = DB(o, l)
        for nxt in path[1:]:
            st = collections.Counter()
            if step(db, nxt, side, st) is None:
                break
            chain += list(analyse(db.orgs, db.ldrs, nxt))
    summarise("canonical-path battles 2+ (merged tables)", chain)
    print("== E[step] per stat for 004ab0f0 (rand()%100 taken uniform), wide clamp [-3,5] / tight [-2,3]")
    for s in (50, 70, 85, 95):
        print("  s=%2d " % s + " ".join("n=%-2d %+.2f/%+.2f" % (n, step_distribution(s, n, False),
                                                            step_distribution(s, n, True))
                                        for n in (0, 1, 2, 4, 10, 20)))


if __name__ == "__main__":
    main()
