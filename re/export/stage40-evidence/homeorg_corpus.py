#!/usr/bin/env python3
"""Stage 40 lane C: how often a leader's .LDR f12 differs from the +0x84 the load-time resolve gives it.

00408b70's org pass sets leader +0x84 to the id of the LAST org (file order) that names the leader's id as its
commander (f5), f18 or a pool entry (f19); a leader no org names keeps f12 (pins-writeback §6, finding 9).
For each campaign battle stem, counts leader rows that some org names (the resolve overwrites +0x84) and, of
those, rows whose f12 differs from the derived id, with what that f12 is: 99999, a .UDT unit id, another .ORG id,
or an id naming neither. The first battle of each campaign (the .BTL's first data row) seeds the army, so it is
listed separately. Read-only.
usage: homeorg_corpus.py [-v] [stem ...]   (default: all campaign stems)"""
import sys, os, glob, collections

R = "/Users/aaymeloglu/git/cwg2/iso/CWG2DATA"
S = R + "/SCENARIO"


# rows / ival / campaign_stems: as writeback_corpus.py (which runs on import).
def rows(stem, ext):
    out = []
    p = os.path.join(S, stem.upper() + "." + ext)
    if not os.path.exists(p):
        return None
    for line in open(p, encoding="latin-1"):
        f = line.rstrip("\r\n").split("\t")
        if not f or not f[0].strip().lstrip("-").isdigit():
            continue
        out.append(f)
    return out


def ival(f, k, d=0):
    try:
        return int(f[k])
    except (IndexError, ValueError):
        return d


def campaign_stems():
    stems = []
    for btl in sorted(glob.glob(R + "/CAMPAIGN/*.BTL")):
        for line in open(btl, encoding="latin-1"):
            f = line.rstrip("\r\n").split("\t")
            if not f or f[0].startswith("#") or f[0].startswith("Current"):
                continue
            for k in [0] + list(range(1, len(f), 2)):
                s = f[k].strip() if k < len(f) else ""
                if s and s != "99999" and s.upper() not in (x.upper() for x in stems) \
                        and os.path.exists(os.path.join(S, s.upper() + ".UDT")):
                    stems.append(s)
    return stems


def first_battles():
    out = []
    for btl in sorted(glob.glob(R + "/CAMPAIGN/*.BTL")):
        for line in open(btl, encoding="latin-1"):
            f = line.rstrip("\r\n").split("\t")
            if not f or not f[0].strip() or f[0].startswith("#") or f[0].startswith("Current"):
                continue
            out.append((os.path.basename(btl), f[0].strip()))
            break
    return out


def pool(r):
    return [int(x) for x in (r[19].replace('"', "").split(",") if len(r) > 19 else []) if x.strip()]


def census(stem):
    org, udt, ldr = rows(stem, "ORG"), rows(stem, "UDT"), rows(stem, "LDR")
    if org is None or udt is None or ldr is None:
        return None
    derived = {}
    for r in org:  # table order; the last org naming an id wins
        oid = ival(r, 0)
        for lid in [ival(r, 5), ival(r, 18)] + pool(r):
            if lid != 99999:
                derived[lid] = oid
    org_ids = {ival(r, 0) for r in org}
    udt_ids = {ival(u, 0) for u in udt}
    c = collections.Counter(leaders=len(ldr))
    diffs = []
    for r in ldr:
        lid, f12 = ival(r, 0), ival(r, 12)
        if lid not in derived:
            continue
        c["named"] += 1
        if f12 == derived[lid]:
            continue
        kind = ("99999" if f12 == 99999 else "unit id" if f12 in udt_ids else
                "other org id" if f12 in org_ids else "neither")
        c["differs"] += 1
        c["differs: f12 is " + kind] += 1
        diffs.append((lid, f12, derived[lid], kind))
    return c, diffs


def main():
    args = sys.argv[1:]
    verbose = "-v" in args
    stems = [a for a in args if not a.startswith("-")] or campaign_stems()
    tot = collections.Counter()
    for s in stems:
        got = census(s)
        if got is None:
            print(f"{s}: missing file")
            continue
        c, diffs = got
        tot.update(c)
        tot["stems"] += 1
        if c["differs"]:
            tot["stems with a difference"] += 1
        print(f"{s:10s} leaders={c['leaders']:4d} named={c['named']:4d} f12!=derived={c['differs']}")
        if verbose:
            for d in diffs:
                print(f"    leader {d[0]} f12={d[1]} derived={d[2]} ({d[3]})")
    print("TOTAL", dict(sorted(tot.items())))
    print("first battles (each seeds a campaign army):")
    ftot = collections.Counter()
    seen = set()
    for btl, s in first_battles():
        got = census(s)
        if got is None:
            print(f"  {btl}: {s} missing file")
            continue
        c, diffs = got
        if s.upper() not in seen:  # several campaigns open on the same stem; count each stem once
            seen.add(s.upper())
            ftot.update(c)
            ftot["stems"] += 1
        print(f"  {btl:14s} {s:10s} named={c['named']:4d} f12!=derived={c['differs']}"
              + "".join(f"\n    leader {d[0]} f12={d[1]} derived={d[2]} ({d[3]})" for d in diffs if verbose))
    print("FIRST-BATTLE TOTAL (distinct stems)", dict(sorted(ftot.items())))


main()
