#!/usr/bin/env python3
"""Model of the Armory's stock (004ae460) and price panels (004ae690, 004ae650) on a battle's own files,
checked against oracle capture 47 (BULL1, Confederate, Bonham's Bde, turn 5 of 48, July 22 1861).
f24 is rebuilt as 004ae240 does at the battle load (pins-reload §7): zero every org, then
level 2: org[unit.org].f24 = 1; else for units on a level-3 org, org[org.+0xa4].f24 = 1.
usage: armory_stock_check.py [STEM] [SIDE] [YEARIDX]   (default BULL1 0 0)"""
import re, sys, math
D = "/Users/aaymeloglu/git/cwg2/iso/CWG2DATA/"
stem = sys.argv[1] if len(sys.argv) > 1 else "BULL1"
side = int(sys.argv[2]) if len(sys.argv) > 2 else 0
year = int(sys.argv[3]) if len(sys.argv) > 3 else 0

def rows(path):  # loader_CountDataRows / atoi 1..999999 rows, tab fields
    for l in open(path, "rb").read().decode("latin1").replace("\r", "").split("\n"):
        f = l.split("\t"); m = re.match(r"\s*[-+]?\d+", f[0])
        if m and 0 < int(m.group()) < 1000000: yield f

def atoi(s):
    m = re.match(r"\s*[-+]?\d+", s); return int(m.group()) if m else 0

# g_WeaponTable: WEAPON.TXT rows with atoi 1..9999, compacted (00406960). strtok collapses empty fields;
# every numeric row has cols 0..16 non-empty (checked), so header columns == loader offsets.
W = [f for f in rows(D + "SPREAD/WEAPON.TXT") if atoi(f[0]) < 10000]
wid = lambda f: atoi(f[0]); wside = lambda f: atoi(f[1]); wtype = lambda f: atoi(f[2])
wcost = lambda f: atoi(f[10]); wbullet = lambda f: atoi(f[9]); wavail = lambda f, y: atoi(f[12 + y])
UT = [atoi(f[0]) for f in rows(D + "SPREAD/UNITTYPE.TXT")]

scf = open(D + f"SCENARIO/{stem}.SCF", "rb").read().decode("latin1")
level = int(re.search(r"(?im)^level=(\d+)", scf).group(1))
orgs = [f for f in rows(D + f"SCENARIO/{stem}.ORG")]
O = [dict(id=atoi(f[0]), type=atoi(f[3]), weapon=atoi(f[4]), side=atoi(f[12]), men=atoi(f[13]),
          f17=atoi(f[17]), lvl=atoi(f[20]), name=f[1], f24=0) for f in orgs]
def last_org(oid):  # 00408b70's ancestor/unit org join: the LAST org with the id (no break)
    k = -1
    for i, o in enumerate(O):
        if o["id"] == oid: k = i
    return k
for o in O: o["a4"] = last_org(o["f17"])  # +0xa4, brigade ancestor index
units = [f for f in rows(D + f"SCENARIO/{stem}.UDT")]
for u in units:
    oi = last_org(atoi(u[1]))
    if oi < 0: continue
    if level == 2: O[oi]["f24"] = 1
    elif O[oi]["lvl"] == 3 and O[oi]["a4"] >= 0: O[O[oi]["a4"]]["f24"] = 1

def ceil_away_slack(x):  # 00475280
    return int(x + 0.999999999) if x >= 0 else -int(-x + 0.999999999)

count = {}
for o in O:  # 004ae460 4ae500..4ae53d
    if o["lvl"] == 2 and o["side"] == side and o["f24"]:
        count[o["type"]] = count.get(o["type"], 0) + 1
stock = [ceil_away_slack(count.get(wtype(w), 0) * wavail(w, year) * 0.01) if wside(w) == side else 0 for w in W]
print(f"{stem} level={level} side={side} year={year} brigades-with-f24 by type: {dict(sorted(count.items()))}")

# The card list for a brigade (004cde90 / 004ce1f0): same type id, same side, stock != 0, or its current weapon.
def cards(org):
    cur = next(i for i, w in enumerate(W) if wid(w) == org["weapon"])  # +0x60: first row with the id
    return cur, [i for i, w in enumerate(W)
                 if (wtype(w) == org["type"] and wside(w) == org["side"] and stock[i] != 0) or i == cur]
if stem == "BULL1" and side == 0:
    bon = next(o for o in O if o["name"] == "Bonham's Bde")
    cur, cs = cards(bon)
    print("Bonham's Bde men", bon["men"], "current", W[cur][3])
    for i in cs[:12]:
        print(f"  {W[i][3]:<28} ${wcost(W[i]):>3} bullet ${wbullet(W[i])}  Avail: {stock[i]}")
    sel = next(i for i in cs if W[i][3].startswith("US '55"))
    trade = (wcost(W[cur]) - wcost(W[sel])) * bon["men"]       # 004ae690(sel, org)
    supply = bon["men"] * wbullet(W[sel])                      # 004ae650(sel, org)
    print("selected", W[sel][3], "trade-in", trade, "full supply", supply)
    capture = [13, 10, 8, 1, 10, 2, 2, 6, 5, 4, 7, 10]         # capture 47, cards in grid order
    got = [stock[i] for i in cs[:12]]
    print("capture 47 Avail match:", got == capture, got)
    print("capture 47 price panels match:", trade == -188518 and supply == 14883)
