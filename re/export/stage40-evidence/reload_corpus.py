#!/usr/bin/env python3
"""Corpus model of the next-battle reload 004aa7d0 (pins-reload.md). Read-only.

Emulated from bytes (pins-reload.md §1-§4):
  org merge     004ad770  first id match; same +0x54 -> refresh f6 f7 f13 f14 f21 f15 f16 f17 (+ f4 if side !=
                player); else whole-record copy; new id -> append. Then the commander relink and the 4-slot
                pool relink, against the PRE-merge leader table (the leader merge runs after, 4aa8ec).
  relinks       004ade50 (leader by id, first match), 004adbf0 (+0x90 == 0 && +0x78 > 0), 004addd0 (first org
                naming L as cmdr/f18 -> (idx, 1); as pool -> (1, 0), the literal 1 at 4ade3b), 004adc20,
                004add40, 004adca0.
  leader merge  004ad6b0  first id match; minted (+0x98) -> whole copy; real -> kept; new -> append.
  vacancies     004ad4d0  orgs with +0x64 == 99999 after both merges (each one runs 004ad5b0; counted only).
  regeneration  004acd00/004acd40/004ad320/0046c0f0, with the MSVC CRT LCG (004df000) when seeded.
  org->unit     004ad3b0.
usage:
  reload_corpus.py --counts            per campaign and side: pairwise (unique edges, pristine tables) and
                                       cumulative (one canonical path) counts; engine tests can pin these.
  reload_corpus.py --counts --fix192   the same with #192's deviation (Andy, 2026-12-04): a pool hit clears the
                                       leader from the holder's pool, not org 1's. engine/tests pin this mode.
  reload_corpus.py --vector PREV NEXT SEED [SIDE]
                                       pairwise merge PREV -> NEXT, then the regeneration with srand(SEED):
                                       draw count, digests and the first regenerated regiments. SIDE = the
                                       player's side (g_CampaignSideFlag, default 0).
Limits: no battle write-back, heal, growth or Armory between battles (pristine tables: every leader is
available unless its .LDR row says otherwise). The #179 ruling (AllWest #Battle9 2Vicks5) is applied, as
btl_walk.py --counts --fix179 and engine/tests/campaign_corpus_test.cpp do.
"""
import os, sys, hashlib, collections

HERE = os.path.dirname(os.path.abspath(__file__))
BTL_WALK = os.path.join(HERE, "..", "stage39-evidence", "btl_walk.py")
_argv, sys.argv = sys.argv, [sys.argv[0]]
exec(open(BTL_WALK).read().split("def counts(")[0])  # ROOT CAMP SCEN lines ini strtok scf first_battle next_row pick
sys.argv = _argv
NONE = 99999
FIX192 = "--fix192" in sys.argv
WEAPON_TXT = os.path.join(ROOT, "SPREAD", "WEAPON.TXT")

# ---------------------------------------------------------------- readers (loader row rules)
def atoi(s):
    s = s.lstrip(" \t"); i = 0
    if i < len(s) and s[i] in "+-": i += 1
    while i < len(s) and s[i].isdigit(): i += 1
    try: return int(s[:i])
    except ValueError: return 0

def data_rows(stem, ext):
    """Rows loader_CountDataRows (00474dc0) counts: atoi(line) in 1..999999, file order."""
    p = None
    for f in os.listdir(SCEN):
        if f.lower() == (stem + "." + ext).lower(): p = os.path.join(SCEN, f)
    if p is None: return None
    out = []
    for l in lines(p):
        l = l.rstrip("\n")
        if 0 < atoi(l) < 1000000: out.append(l.split("\t"))
    return out

def subfield(field, k):
    """00475560 loader_GetSubField(field, ',', k): keeps only digits and '-' of the k-th ','-separated part
    (so the 117 files' quoted f19 lists read as plain numbers), then atoi; a missing part reads 0."""
    parts = field.split(",")
    part = parts[k] if k < len(parts) else ""
    return atoi("".join(c for c in part if c.isdigit() or c == "-"))

def fi(f, k, d=0):
    return atoi(f[k]) if k < len(f) else d

def read_org(stem):
    rows = data_rows(stem, "ORG")
    if rows is None: return None
    out = []
    for f in rows:
        pool = [subfield(f[19] if len(f) > 19 else "", k) for k in range(4)]
        out.append(dict(id=fi(f, 0), type=fi(f, 3), weap=fi(f, 4), cmdr=fi(f, 5), f6=fi(f, 6), f7=fi(f, 7),
                        f8=fi(f, 8), f9=fi(f, 9), f10=fi(f, 10), f11=fi(f, 11), side=fi(f, 12), f13=fi(f, 13),
                        f14=fi(f, 14), f15=fi(f, 15), f16=fi(f, 16), f17=fi(f, 17), f18=fi(f, 18, NONE),
                        pool=pool, level=fi(f, 20), f21=fi(f, 21), f22=fi(f, 22), widx=None))
    return out

def read_ldr(stem):
    rows = data_rows(stem, "LDR")
    if rows is None: return None
    clamp01 = lambda v: v if v in (0, 1) else 0  # 00407040: f14..f17 keep 0/1, else 0 (407284..40728f)
    return [dict(id=fi(f, 0), health=fi(f, 10), ooa=clamp01(fi(f, 14)), minted=clamp01(fi(f, 16)))
            for f in rows]

def read_udt(stem):
    rows = data_rows(stem, "UDT")
    if rows is None: return None
    return [dict(id=fi(f, 0), org=fi(f, 1), weap=fi(f, 5), leader=fi(f, 6), side=fi(f, 19)) for f in rows]

def read_weapons():
    """g_WeaponTable: 00406960 keeps rows with atoi 1..9999, compacted, file order. +0 id, +4 side,
    +8 UnitType (col 2), +0x68 Full Supply (col 8)."""
    out = []
    for l in lines(WEAPON_TXT):
        l = l.rstrip("\n")
        if 0 < atoi(l) < 10000:
            f = l.split("\t"); out.append((fi(f, 0), fi(f, 1), fi(f, 2), fi(f, 8)))
    return out

WEAPONS = read_weapons()
WIDX = {}
for k, w in enumerate(WEAPONS): WIDX.setdefault(w[0], k)  # 00408b70 weapon join breaks: first match

# ---------------------------------------------------------------- campaign DB with a holder index
class DB:
    def __init__(self, orgs, ldrs):
        self.orgs, self.ldrs = [], []
        self.org_by_id, self.ldr_by_id = {}, {}
        self.refs = collections.defaultdict(set)  # leader id -> org indices naming it (cmdr/f18/pool)
        for o in orgs: self.append_org(dict(o, pool=list(o["pool"])))
        for l in ldrs: self.append_ldr(dict(l))

    def _ref(self, i):
        o = self.orgs[i]
        for v in [o["cmdr"], o["f18"]] + o["pool"]: self.refs[v].add(i)

    def _unref(self, i):
        o = self.orgs[i]
        for v in [o["cmdr"], o["f18"]] + o["pool"]: self.refs[v].discard(i)

    def append_org(self, o):
        self.orgs.append(o); self.org_by_id.setdefault(o["id"], len(self.orgs) - 1); self._ref(len(self.orgs) - 1)

    def append_ldr(self, l):
        self.ldrs.append(l); self.ldr_by_id.setdefault(l["id"], len(self.ldrs) - 1)

    def set(self, i, key, val, k=None):
        self._unref(i)
        if k is None: self.orgs[i][key] = val
        else: self.orgs[i][key][k] = val
        self._ref(i)

    # 004ade50: leader index by id, first match
    def ade50(self, L): return self.ldr_by_id.get(L)
    # 004adbf0
    def adbf0(self, k): l = self.ldrs[k]; return l["ooa"] == 0 and l["health"] > 0
    # 004addd0: scans orgs 0..n-1, per org cmdr, f18, then pool; pool hit returns literal 1, flag 0
    def addd0(self, L, limit=None):
        for i in sorted(self.refs.get(L, ())):
            if limit is not None and i >= limit: break
            o = self.orgs[i]
            if o["cmdr"] == L or o["f18"] == L: return i, 1
            if L in o["pool"]: self.holder = i; return 1, 0
        return NONE, 0
    # the org 004adc20 clears after a 004addd0 result: with --fix192 a pool hit clears the actual holder
    def clear_target(self, r, flag): return self.holder if FIX192 and flag == 0 and r != NONE else r
    # 004adc20
    def adc20(self, L, r, st=None, cause=None):
        if r == NONE: return
        o = self.orgs[r]
        if o["cmdr"] == L:
            self.set(r, "cmdr", NONE)
            if st is not None: st["vacated_" + cause] += 1
        if o["f18"] == L: self.set(r, "f18", NONE)
        if L in o["pool"]: self.set(r, "pool", NONE, o["pool"].index(L))  # 004add40
    # 004adca0: first 99999 slot, if any
    def adca0(self, P, i, st):
        o = self.orgs[i]
        if NONE in o["pool"]:
            if P in o["pool"]: st["pool_dup"] += 1
            self.set(i, "pool", P, o["pool"].index(NONE)); st["pool_add"] += 1
        else:
            st["pool_full"] += 1

def merge(db, nxt_orgs, nxt_ldrs, player_side, st):
    """004ad770 then 004ad6b0, in the reload's order."""
    for n in nxt_orgs:
        st["org_rows"] += 1
        found = db.org_by_id.get(n["id"])
        L = n["cmdr"]
        if found is not None:
            i = found
            o = db.orgs[i]
            if o["type"] == n["type"]:
                st["org_update"] += 1
                for key in ("f6", "f7", "f13", "f14", "f21", "f15", "f16", "f17"): o[key] = n[key]
                if o["side"] != player_side: o["weap"] = n["weap"]; o["widx"] = None
            else:
                st["org_replace"] += 1
                db._unref(i); db.orgs[i] = dict(n, pool=list(n["pool"])); db._ref(i)
            # commander relink, update/replace arm (4ad8d5..4ad99b)
            k = db.ade50(L)
            if k is None:
                st["cmdr_newleader"] += 1; db.set(i, "cmdr", L); db.set(i, "f18", L)
            elif not db.adbf0(k):
                st["cmdr_unavailable"] += 1; st["vacated_unavailable"] += 1
                db.set(i, "cmdr", NONE); db.set(i, "f18", NONE)
            else:
                r, flag = db.addd0(L)
                if r == i: st["cmdr_self"] += 1
                elif r == NONE or flag == 0:
                    st["cmdr_free" if r == NONE else "cmdr_poolquirk"] += 1
                    db.adc20(L, db.clear_target(r, flag), st, "poolquirk_org1"); db.set(i, "cmdr", L); db.set(i, "f18", L)
                else: st["cmdr_other_kept"] += 1
            pool_relink(db, i, n, None, st)
        else:
            st["org_append"] += 1
            i = len(db.orgs)  # g_NumOrgs, not yet incremented: addd0 scans 0..i-1 (4ada8c compares to it)
            rec = dict(n, pool=list(n["pool"]))
            db.orgs.append(rec); db.org_by_id.setdefault(rec["id"], i)  # placed now; scans are limited to < i
            k = db.ade50(L)
            if k is None:
                st["cmdr_newleader"] += 1; rec["cmdr"] = L; rec["f18"] = L
            elif not db.adbf0(k):
                st["cmdr_unavailable"] += 1; st["vacated_unavailable"] += 1; rec["cmdr"] = NONE; rec["f18"] = NONE
            else:
                r, flag = db.addd0(L, limit=i)
                if r == i:  # 4ada8c holds only for a pool hit's literal 1 at i == 1 (a one-org army): no take, no install
                    st["cmdr_self"] += 1; db._ref(i); pool_relink(db, i, n, i, st); continue
                st["append_install_" + ("free" if r == NONE else "poolquirk" if flag == 0 else "steal")] += 1
                db.adc20(L, db.clear_target(r, flag), st, "append_take" if flag else "poolquirk_org1"); rec["cmdr"] = L; rec["f18"] = L
            db._ref(i)
            pool_relink(db, i, n, i, st)

    for n in nxt_ldrs:
        st["ldr_rows"] += 1
        k = db.ade50(n["id"])
        if k is None: st["ldr_append"] += 1; db.append_ldr(dict(n))
        elif db.ldrs[k]["minted"]: st["ldr_replace_minted"] += 1; db.ldrs[k] = dict(n)
        else: st["ldr_kept"] += 1

def pool_relink(db, i, n, limit, st):
    for P in n["pool"]:  # file pool slots +0xb0..+0xbc
        if P == NONE: continue
        k = db.ade50(P)
        if k is None or (db.adbf0(k) and db.addd0(P, limit=limit)[0] == NONE):
            db.adca0(P, i, st)

# ---------------------------------------------------------------- regeneration (004acd00 / 004acd40 / 004ad320)
class Crt:
    def __init__(self, seed): self.s = seed & 0xffffffff; self.n = 0
    def rand(self):
        self.s = (self.s * 0x343fd + 0x269ec3) & 0xffffffff; self.n += 1
        return (self.s >> 16) & 0x7fff

def rnd(x):  # 00475250: x >= 0 -> x + 0.5, else x - 0.5; __ftol truncates
    return int(x + 0.5) if x >= 0 else int(x - 0.5)

def draw(crt, base, i, spread, s):  # 004ad320
    if s != 0 and i != 0:
        sign = 1 if rnd(s / i) <= base else -1
        return base + sign * (crt.rand() % spread)
    return base + crt.rand() % (2 * spread + 1) - spread

A_WEAP, B_F67, C_F910, D_MEN = (2, 1), (10, 5), (4, 2), (0.5, 0.25)  # 4acd46..4acda1, indexed by brigade side

def resolve(db):
    """00408b70's org joins the regeneration reads: +0xa4 = last org whose id == f17; +0x60 = first weapon."""
    last = {}
    for k, o in enumerate(db.orgs): last[o["id"]] = k
    for o in db.orgs:
        if o["level"] == 3 and o["f17"] not in last: STATS["f17_unresolved_level3"] += 1
        # no match leaves +0xa4 as it was: 0 in a record fresh from a file (calloc'd tables), stale if carried
        o["f17idx"] = last.get(o["f17"], o.get("f17idx", 0))
        o["widx"] = WIDX.get(o["weap"])  # 00408b70 re-derives the first row with the id (it breaks)

STATS = collections.Counter()
def regenerate(db, st, crt=None):
    STATS.clear(); resolve(db); st.update(STATS)
    out = []
    by_idx, by_id = collections.Counter(), collections.defaultdict(list)
    for j, o in enumerate(db.orgs):
        if o["level"] == 3: by_idx[o["f17idx"]] += 1
        by_id[o["f17"]].append(j)
    for p, b in enumerate(db.orgs):
        if b["level"] != 2: continue
        st["brigades"] += 1
        n = by_idx[p]                                         # 0046c0f0: +0xa4 == p and +0xd4 == 3
        col = [j for j in by_id[b["id"]] if j != p]           # 4ace10..4ace42: +0xa0 == id, j != p, no level test
        if n == 0: st["brig_n0"] += 1; continue  # 4ace00 jle: no collection, no assert
        if len(col) != n: st["assert_44a_count_ne_collected"] += 1
        if any(db.orgs[j]["level"] != 3 for j in col[:n]): st["collected_not_level3"] += 1
        if len(col) < n: st["collected_short"] += 1; continue
        if n == 1:
            st["brig_n1"] += 1
            r = db.orgs[col[0]]
            for key in ("f6", "f7", "f9", "f10", "f11", "f13", "f14", "type", "widx", "weap"): r[key] = b[key]
            r["f8"] = 99
            out.append(col[0]); continue
        st["brig_n2plus"] += 1
        s = b["side"]
        if s not in (0, 1): st["brig_side_not_01"] += 1; continue
        st["draws"] += 6 * n - 1
        if b["widx"] is None: st["brig_weapon_unresolved"] += 1
        spread_men = rnd(b["f13"] / n * D_MEN[s])
        if spread_men == 0 and n >= 3: st["hazard_men_spread0_n3"] += 1
        # the type write (step 1) draws nothing, so it applies unseeded too: a later merge's update/replace
        # test reads +0x54 (without it the cum lines counted 8 updates that are replaces)
        for j in col[:n]: db.orgs[j]["type"] = b["type"]
        if crt is None: continue
        S6 = S7 = S9 = S10 = SM = 0
        for i, j in enumerate(col[:n]):
            r = db.orgs[j]
            r["type"] = b["type"]
            r["f6"] = draw(crt, b["f6"], i, B_F67[s], S6); S6 += r["f6"]
            r["f7"] = draw(crt, b["f7"], i, B_F67[s], S7); S7 += r["f7"]
            r["f9"] = draw(crt, b["f9"], i, C_F910[s], S9); S9 += r["f9"]
            r["f10"] = draw(crt, b["f10"], i, C_F910[s], S10); S10 += r["f10"]
            for key in ("f6", "f7", "f9", "f10"): r[key] = min(99, max(1, r[key]))
            bw = b["widx"] if b["widx"] is not None else 0
            w = draw(crt, bw, i, A_WEAP[s], 0)
            if 0 < w < len(WEAPONS) and WEAPONS[w][2] == b["type"]:
                r["widx"], r["weap"] = w, WEAPONS[w][0]
            else:
                r["widx"], r["weap"] = b["widx"], b["weap"]
            r["f11"] = b["f11"]
            if r["widx"] is not None and r["f11"] > WEAPONS[r["widx"]][3]: r["f11"] = WEAPONS[r["widx"]][3]
            if n - i == 1:
                r["f13"] = b["f13"] - SM
            else:
                if spread_men == 0 and i != 0 and SM != 0: raise ZeroDivisionError("rand() %% 0 (brigade %d)" % b["id"])
                r["f13"] = draw(crt, rnd(b["f13"] / n), i, spread_men, SM)
            SM += r["f13"]
            r["f14"] = rnd(b["f14"] / b["f13"] * r["f13"]) if b["f13"] else -2 ** 31
            r["f13"] = max(1, r["f13"]); r["f14"] = max(1, r["f14"])
            out.append(j)
    return out

def org_to_units(db, units, st):  # 004ad3b0 (after a resolve; the unit's org by id, LAST match: 00408b70 has no break)
    res = []
    last = {}
    for k, o in enumerate(db.orgs): last[o["id"]] = k
    for u in units:
        st["units"] += 1
        k = last.get(u["org"])
        if k is None:  # unit +0x08 stays 0 (calloc'd, written only on a match): the unit copies org 0
            st["unit_org_unresolved_copies_org0"] += 1
            if not db.orgs: continue
            k = 0
        o = db.orgs[k]
        if o["level"] == 3: st["units_on_level3"] += 1
        sup = WEAPONS[o["widx"]][3] if o.get("widx") is not None else None
        res.append((u["id"], o["weap"], o["cmdr"], o["f6"], o["f7"], o["f9"], o["f10"], sup))
    return res

# ---------------------------------------------------------------- the campaign graph
def campaign_graph(fix179=True):
    """{(btl, side): (first stem, edges [(prev, next)] in discovery order, canonical path)}"""
    out = {}
    for cmpf in sorted(f for f in camp_files if f.endswith(".cmp")):
        c = ini(os.path.join(CAMP, camp_files[cmpf]))
        btl = c["database"][0]
        L = lines(os.path.join(CAMP, camp_files[btl.lower()]))
        if fix179 and btl.lower() == "allwest.btl":
            sec = None
            for k, l in enumerate(L):
                if l.startswith("#Battle"): sec = l.split("\t")[0]
                f = l.split("\t")
                if sec == "#Battle9" and f[0] == "2Vicks5" and f[9] == "EC Stones4":
                    f[9] = "EC 3Vicks5"; L[k] = "\t".join(f)
        fb = first_battle(L)

        def successors(stem, bn, side, outcomes=range(1, 6)):
            s = scf(stem)
            cur = stem
            if s is not None:
                fn = s["filename"][0]; cur = fn.rsplit(".", 1)[0] if "." in fn else fn
            got, err = next_row(L, bn + 1, cur)
            if err: return []
            toks, res = got[1], []
            for outcome in outcomes:
                name = pick(toks[(outcome - 1) * 2 + 1].rstrip("\n"), outcome, side)
                if name in ("EC", "LC", "WC"): continue
                res.append(strtok(name, " "))
            return res

        for side in (0, 1):
            seen, stack, edges, eseen = set(), [(fb, 0)], [], set()
            while stack:
                stem, bn = stack.pop()
                if (stem.lower(), bn) in seen: continue
                seen.add((stem.lower(), bn))
                for toks in successors(stem, bn, side):
                    for t in toks:
                        if (stem.lower(), t.lower()) not in eseen:
                            eseen.add((stem.lower(), t.lower())); edges.append((stem, t))
                        stack.append((t, bn + 1))
            # canonical path: the player's major victory each time (side 0 column 1, side 1 column 5);
            # a choice takes its first token
            path, stem, bn = [fb], fb, 0
            while True:
                nx = successors(stem, bn, side, outcomes=(1 if side == 0 else 5,))
                if not nx or bn > 40: break
                stem, bn = nx[0][0], bn + 1
                path.append(stem)
            out[(btl, side)] = (fb, edges, path)
    return out

_CACHE = {}
def load(stem):  # cached; DB() copies the records it keeps
    k = stem.lower()
    if k not in _CACHE: _CACHE[k] = (read_org(stem), read_ldr(stem), read_udt(stem))
    o, l, u = _CACHE[k]
    return ([dict(x, pool=list(x["pool"])) for x in o] if o is not None else None,
            [dict(x) for x in l] if l is not None else None, u)

def step(db, stem, side, st, crt=None):
    o, l, u = load(stem)
    if o is None or l is None or u is None: st["missing_files"] += 1; return None
    before = sum(1 for x in db.orgs if x["cmdr"] == NONE)
    merge(db, o, l, side, st)
    # the model never runs 004ad5b0, so a vacancy stays vacant: count only the ones this merge added
    st["vacancies_new"] += sum(1 for x in db.orgs if x["cmdr"] == NONE) - before
    regs = regenerate(db, st, crt)
    return regs, org_to_units(db, u, st)

KEYS = ["org_rows", "org_update", "org_replace", "org_append",
        "cmdr_newleader", "cmdr_unavailable", "cmdr_self", "cmdr_free", "cmdr_poolquirk", "cmdr_other_kept",
        "append_install_free", "append_install_poolquirk", "append_install_steal",
        "pool_add", "pool_dup", "pool_full",
        "ldr_rows", "ldr_kept", "ldr_replace_minted", "ldr_append", "vacancies_new", "vacated_unavailable",
        "vacated_append_take", "vacated_poolquirk_org1",
        "brigades", "brig_n0", "brig_n1", "brig_n2plus", "draws", "assert_44a_count_ne_collected",
        "collected_not_level3", "collected_short", "brig_side_not_01", "brig_weapon_unresolved",
        "hazard_men_spread0_n3", "f17_unresolved_level3", "units", "units_on_level3", "unit_org_unresolved_copies_org0",
        "dup_org_ids", "dup_ldr_ids", "missing_files"]

def dup_ids(rows): c = collections.Counter(r["id"] for r in rows); return sum(v - 1 for v in c.values() if v > 1)

def counts():
    g = campaign_graph()
    tot_pair, tot_cum = collections.Counter(), collections.Counter()
    print("# pairwise: every unique (prev -> next) edge reached, prev's .ORG/.LDR as the campaign table")
    print("# cumulative: battle 1's files, then each canonical-path battle merged in order (no write-back)")
    print("# columns: mode campaign side edges|path_len " + " ".join(KEYS) + " max_orgs max_ldrs")
    for (btl, side), (fb, edges, path) in sorted(g.items()):
        st = collections.Counter()
        for prev, nxt in edges:
            o, l, _ = load(prev)
            if o is None or l is None: st["missing_files"] += 1; continue
            st["dup_org_ids"] += dup_ids(o); st["dup_ldr_ids"] += dup_ids(l)
            step(DB(o, l), nxt, side, st)
        tot_pair.update(st)
        print("pair %s %d %d %s - -" % (btl, side, len(edges), " ".join(str(st[k]) for k in KEYS)))
        st = collections.Counter()
        o, l, _ = load(path[0])
        db = DB(o, l)
        st["dup_org_ids"] += dup_ids(o); st["dup_ldr_ids"] += dup_ids(l)
        for nxt in path[1:]:
            step(db, nxt, side, st)
        tot_cum.update(st)
        print("cum  %s %d %d %s %d %d" % (btl, side, len(path), " ".join(str(st[k]) for k in KEYS),
                                          len(db.orgs), len(db.ldrs)))
    print("TOTAL pair " + " ".join("%s=%d" % (k, tot_pair[k]) for k in KEYS))
    print("TOTAL cum  " + " ".join("%s=%d" % (k, tot_cum[k]) for k in KEYS))
    # capacity: the union of ids over every stem a campaign can reach bounds the DB (3000 orgs, 7000 leaders)
    worst = (0, 0, "")
    for (btl, side), (fb, edges, path) in g.items():
        stems = {fb.lower()} | {n.lower() for _, n in edges}
        oi, li = set(), set()
        for s in stems:
            o, l, _ = load(s)
            if o: oi |= {x["id"] for x in o}
            if l: li |= {x["id"] for x in l}
        worst = max(worst, (len(oi), len(li), btl))
    print("CAPACITY max union of org ids %d, leader ids %d (%s); tables hold 3000 / 7000 (405ce1, 0x111700/0xa0)"
          % worst)

def vector(prev, nxt, seed, side):
    o, l, _ = load(prev)
    db, st, crt = DB(o, l), collections.Counter(), Crt(seed)
    regs, units = step(db, nxt, side, st, crt)
    h = hashlib.sha1()
    for j in regs:
        r = db.orgs[j]
        h.update(repr((r["id"], r["type"], r["weap"], r["widx"], r["f6"], r["f7"], r["f8"], r["f9"], r["f10"],
                       r["f11"], r["f13"], r["f14"])).encode())
    hu = hashlib.sha1(repr(units).encode())
    print("vector %s -> %s seed %d side %d: new vacancies %d draws %d (model %d) regiments %d" %
          (prev, nxt, seed, side, st["vacancies_new"], crt.n, st["draws"], len(regs)))
    print("regiment digest %s" % h.hexdigest())
    print("unit digest     %s" % hu.hexdigest())
    for j in regs[:6]:
        r = db.orgs[j]
        print("  org %d: weap %d f6 %d f7 %d f8 %d f9 %d f10 %d f11 %d f13 %d f14 %d" %
              (r["id"], r["weap"], r["f6"], r["f7"], r["f8"], r["f9"], r["f10"], r["f11"], r["f13"], r["f14"]))
    for u in units[:4]:
        print("  unit %d: weap %d leader %d col7 %d col8 %d col10 %d col11 %d supply %s" % u)

if __name__ == "__main__":
    if "--counts" in sys.argv: counts()
    elif "--vector" in sys.argv:
        a = sys.argv[sys.argv.index("--vector") + 1:]
        vector(a[0], a[1], int(a[2]), int(a[3]) if len(a) > 3 else 0)
    else: print(__doc__)
