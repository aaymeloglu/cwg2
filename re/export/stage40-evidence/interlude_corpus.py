#!/usr/bin/env python3
"""Corpus facts for the between-battles pass (pins-interlude.md). Read-only.

usage: interlude_corpus.py [CAMPAIGN_STEM ...]   (default: every CAMPAIGN/*.BTL)

Per campaign battle stem (every token of the .BTL that names a scenario):
  * the inputs 004aae70/004ab0f0 read from the fought battle's scenario-info block (0x4eb958):
    level= ([0x4ec18c]), lyear= ([0x4ec1d4], the 0x4fb870 row index), and the turn count
    00470410 computes (< 30 selects the tight clamp);
  * leaders 004acc40 rolls for at the start (health 1..98) and dead ones (health <= 0);
  * orgs with f13 == 0 (the x87 divide by zero in 004aae70: f14/f13 and the f9 re-weight);
  * level-2/3 orgs whose corps/division ancestor id is not an org of the file (the f23 propagation
    in 004aab80 indexes +0x94/+0x9c without a check);
  * division/corps commanders whose 004ab390/004ab3e0/004ab430 count is 0 (the other divide);
  * promotion candidates: an org's f18 leader whose RANK index is above (junior to) the BRANCH
    "target" rank index for (side, level) -- 004ac990's test, with the org's own level standing in
    for the leader's +0x88 org; promo_elig applies 004ab480's org gates (no +0x9c) and the
    leader's health/out-of-action from the .LDR;
  * rename candidates: an org whose name equals 00474170's generic name for its f18 leader
    (last word of the name + "'s " + BRANCH suffix(level+1)) -- the 640 path in 004ab480.
The file values stand in for the campaign table, which also holds the orgs and leaders of earlier
battles: treat the counts as what a campaign's first appearance of each stem gives.
"""
import os
import sys

ROOT = "/Users/aaymeloglu/git/cwg2/iso/CWG2DATA"
SCN = os.path.join(ROOT, "SCENARIO")
CMP = os.path.join(ROOT, "CAMPAIGN")
SPREAD = os.path.join(ROOT, "SPREAD")
DAYS = (31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31)  # 0x4ed108 (bytes)
NONE = 99999


def table(path):
    out = []
    for line in open(path, encoding="latin-1"):
        f = line.rstrip("\r\n").split("\t")
        try:
            k = int(f[0])
        except ValueError:
            continue
        out.append(f)
    return out


def ival(f, i, default=NONE):
    try:
        return int(f[i])
    except (IndexError, ValueError):
        return default


def scf(stem):
    kv = {}
    for line in open(os.path.join(SCN, stem.upper() + ".SCF"), encoding="latin-1"):
        if "=" in line:
            k, v = line.rstrip("\r\n").split("=", 1)
            kv.setdefault(k.strip(), v.strip())
    return kv


def day_of(month, day):
    # 00470410's month walk: the whole months before `month`, then `day` (0-based, as stored).
    return sum(DAYS[i] for i in range(month)) + day


def total_turns(kv, nturns):
    g = lambda k: int(kv.get(k, "0"))
    first = day_of(g("fmonth"), g("fday")) + g("fyear") * 365
    last = day_of(g("lmonth"), g("lday")) + g("lyear") * 365
    t = g("ltime") + (last - first) * nturns - g("ftime")
    return t + 1 if t >= 0 else t


def last_word(name):
    # 004745e0 = 00474610 (reverse) -> 004755d0 (copy to the first space) -> 00474610.
    return name.rsplit(" ", 1)[-1] if " " in name else name


def stems_of(btl):
    out = []
    for f in table_any(btl):
        for tok in f:
            for t in tok.split():
                if t in ("EC", "LC", "WC", "99999") or t.startswith("#"):
                    continue
                if os.path.exists(os.path.join(SCN, t.upper() + ".SCF")) and t not in out:
                    out.append(t)
    return out


def table_any(path):
    return [line.rstrip("\r\n").split("\t") for line in open(path, encoding="latin-1")][1:]


def main():
    nturns = sum(1 for line in open(os.path.join(SPREAD, "TURNTIME.TXT"), encoding="latin-1") if line.strip())
    rank_rows = table(os.path.join(SPREAD, "RANK.TXT"))
    rank_idx = {}
    for i, r in enumerate(rank_rows):
        rank_idx.setdefault(int(r[0]), i)  # 00408b70: first match
    branch = {}
    for r in table(os.path.join(SPREAD, "BRANCH.TXT")):
        bid = int(r[0])
        # docs/formats/branch-rank.md: col 8+6L Union target, 9+6L Conf target; suffix L at col 2+L.
        tgt = {}
        for L in range(4):
            tgt[(1, L)] = rank_idx.get(ival(r, 8 + 6 * L), 0)
            tgt[(0, L)] = rank_idx.get(ival(r, 9 + 6 * L), 0)
        branch[bid] = (tgt, [r[2 + L] if len(r) > 2 + L else "" for L in range(4)])

    camps = sys.argv[1:] or sorted(f[:-4] for f in os.listdir(CMP) if f.upper().endswith(".BTL"))
    seen = set()
    agg = dict(stems=0, tight=0, lyear_bad=0, f13zero=0, f13zero_unit=0, anc_bad=0, promo=0, promo_elig=0, rename=0,
               heal=0, zero_cnt=0)
    lyears, levels = {}, {}
    for camp in camps:
        btl = os.path.join(CMP, camp.upper() + ".BTL")
        for stem in stems_of(btl):
            if stem.upper() in seen:
                continue
            seen.add(stem.upper())
            kv = scf(stem)
            level = int(kv.get("level", "0"))
            lyear = int(kv.get("lyear", "0"))
            tt = total_turns(kv, nturns)
            orgs = table(os.path.join(SCN, stem.upper() + ".ORG"))
            ldrs = table(os.path.join(SCN, stem.upper() + ".LDR"))
            udts = table(os.path.join(SCN, stem.upper() + ".UDT"))
            org_by_id = {}
            for o in orgs:
                org_by_id.setdefault(ival(o, 0), o)
            ldr_by_id = {}
            for l in ldrs:
                ldr_by_id[ival(l, 0)] = l  # 00408b70 resolves leader ids to the last row
            has_unit = set()
            for u in udts:
                has_unit.add(ival(u, 1))
                has_unit.add(ival(u, 22))
            heal = sum(1 for l in ldrs if 1 <= ival(l, 10) <= 98)
            dead = sum(1 for l in ldrs if ival(l, 10) <= 0)
            f13zero = [o for o in orgs if ival(o, 13) == 0]
            f13zero_unit = [o for o in f13zero if ival(o, 0) in has_unit]
            anc_bad = 0
            for o in orgs:
                lv = ival(o, 20)
                if lv == 2 and level == 2 and (ival(o, 15) not in org_by_id or ival(o, 16) not in org_by_id):
                    anc_bad += 1
                if lv == 3 and level == 3 and ival(o, 16) not in org_by_id:
                    anc_bad += 1
            zero_cnt = 0
            for o in orgs:
                lv, oid = ival(o, 20), ival(o, 0)
                if lv not in (0, 1) or ival(o, 5) == NONE:
                    continue
                if level == 2 and lv == 0:
                    n = sum(1 for c in orgs if ival(c, 15) == oid and ival(c, 20) == 2 and ival(c, 0) in has_unit)
                elif level == 2 and lv == 1:
                    n = sum(1 for c in orgs if ival(c, 16) == oid and ival(c, 20) == 2 and ival(c, 0) in has_unit)
                elif level == 3 and lv == 1:
                    n = sum(1 for c in orgs if ival(c, 16) == oid and ival(c, 20) == 3 and ival(c, 0) in has_unit)
                else:
                    continue
                zero_cnt += n == 0
            promo = promo_elig = rename = 0
            org_has_unit = lambda oid: oid in has_unit
            for o in orgs:
                lv = ival(o, 20)
                l = ldr_by_id.get(ival(o, 18))
                if l is None or not 0 <= lv <= 3:
                    continue
                side, bid = ival(l, 3), ival(l, 4)
                if bid in branch and side in (0, 1):
                    tgt, suffix = branch[bid]
                    if rank_idx.get(ival(l, 5), -1) > tgt[(side, lv)]:
                        promo += 1
                        # 004ab480's gates (bytes 4ab67b..4ab7b8), leader +0x9c not modelled (0):
                        # scale 2 regiment -> its brigade (f17) has a unit; else the org has a unit;
                        # leader health > 0 and not out of action (.LDR f10, f14).
                        if level != 3 and lv == 3:
                            elig = org_has_unit(ival(o, 17))
                        else:
                            elig = org_has_unit(ival(o, 0))
                        if elig and ival(l, 10) > 0 and ival(l, 14, 0) == 0:
                            promo_elig += 1
                    if o[1] == last_word(l[1]) + "'s " + suffix[lv]:
                        rename += 1
            print(f"{camp:9s} {stem:10s} level={level} lyear={lyear} turns={tt:3d}{' <30' if tt < 30 else '    '}"
                  f" heal(1..98)={heal:3d} dead={dead:2d} f13==0={len(f13zero):2d} (with unit {len(f13zero_unit)})"
                  f" anc_bad={anc_bad} zero_cnt={zero_cnt} promo_cand={promo} promo_elig={promo_elig} rename_cand={rename}")
            agg["stems"] += 1
            agg["tight"] += tt < 30
            agg["lyear_bad"] += not 0 <= lyear <= 4
            agg["f13zero"] += len(f13zero)
            agg["f13zero_unit"] += len(f13zero_unit)
            agg["anc_bad"] += anc_bad
            agg["promo"] += promo
            agg["promo_elig"] += promo_elig
            agg["rename"] += rename
            agg["heal"] += heal
            agg["zero_cnt"] += zero_cnt
            lyears[lyear] = lyears.get(lyear, 0) + 1
            levels[level] = levels.get(level, 0) + 1
    print("TOTAL", agg, "lyear", dict(sorted(lyears.items())), "level", dict(sorted(levels.items())))


if __name__ == "__main__":
    main()
