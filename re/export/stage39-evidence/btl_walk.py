#!/usr/bin/env python3
"""Corpus walk of the 17 shipped campaigns, emulating the original's readers (pins-flow.md §G1/§G3).

Emulated from bytes:
  first battle  004a6810: first line whose first 7 chars == "#Battle", next line, strtok("\\t") token 0.
  current stem  0042d020 copies the scenario's SCF `filename=` (struct +0) and 004a6590 strips the
                extension (00474f20); the row match is _strnicmp(line, stem, strlen(stem)) -- a PREFIX match,
                scanning from the "#Battle%d" marker to EOF (not bounded by the next marker).
  marker        "#Battle%d" with battlenum (incremented before the read), compared over strlen(marker) chars.
  columns       strtok(line, "\\t") -- runs of tabs collapse; outcome i takes token (i-1)*2+1, value the next.
  pick          004aa150: player lost (side 0: outcome>=4; side 1: outcome<=2) -> name token 1;
                else 1 token -> it; t1 starts "EC" -> t2; t2 starts "EC" -> t2; else the whole field (choice).
  end           0042d020: exact "WC" / "LC" / "EC" -> campaign end (0x3db); >1 space token -> choice (0x3e3),
                walked here as every listed token; else the next battle.
usage: btl_walk.py [--verbose]
       btl_walk.py --counts [--fix179]
  --counts   per campaign and side: states (stem, battlenum) reached from the first battle, choice
             reaches (one per state and outcome column whose pick has >1 token), campaign ends, failed
             lookups. engine/tests/campaign_corpus_test.cpp pins these numbers.
  --fix179   apply the #179 ruling first: AllWest.btl #Battle9 row 2Vicks5, Union Major "EC Stones4"
             reads "EC 3Vicks5".
"""
import os, re, sys, collections
ROOT = "/Users/aaymeloglu/git/cwg2/iso/CWG2DATA"
CAMP, SCEN = os.path.join(ROOT, "CAMPAIGN"), os.path.join(ROOT, "SCENARIO")
VERBOSE = "--verbose" in sys.argv
scen_files = {f.lower() for f in os.listdir(SCEN)}
camp_files = {f.lower(): f for f in os.listdir(CAMP)}

def lines(path):  # text-mode fgets: CRLF -> LF, the '\n' stays on the line
    with open(path, "rb") as fh:
        return [l.decode("latin1").replace("\r\n", "\n") for l in fh.read().split(b"\n") if l != b""]

def ini(path):
    d = collections.defaultdict(list)
    for l in lines(path):
        if "=" in l:
            k, v = l.split("=", 1); d[k.strip().lower()].append(v.strip())
    return d

def strtok(s, delims):
    return [t for t in re.split("[" + re.escape(delims) + "]", s) if t != ""]

def scf(stem):
    p = os.path.join(SCEN, stem + ".SCF")
    for f in os.listdir(SCEN):
        if f.lower() == (stem + ".scf").lower(): p = os.path.join(SCEN, f)
    return ini(p) if os.path.exists(p) else None

def first_battle(L):
    for i, l in enumerate(L):
        if l[:7] == "#Battle":
            return strtok(L[i + 1], "\t")[0] if i + 1 < len(L) else None
    return None

def next_row(L, battlenum, cur_stem):
    marker = "#Battle%d" % max(battlenum, 1)
    i = next((k for k, l in enumerate(L) if l[:len(marker)] == marker), None)
    if i is None: return None, "marker %s not found" % marker
    for k in range(i + 1, len(L)):
        if L[k][:len(cur_stem)].lower() == cur_stem.lower():
            return (k, strtok(L[k], "\t")), None
    return None, "row for %r not found after %s" % (cur_stem, marker)

def pick(field, outcome, side):
    toks = strtok(field, " ")
    lost = (outcome >= 4) if side == 0 else (outcome <= 2)
    if lost: return toks[0] if toks else ""
    if len(toks) == 1: return toks[0]
    if toks[0][:2] == "EC": return toks[1]
    if toks[1][:2] == "EC": return toks[1]
    return field

def counts(fix179):
    print("campaign | side | states | choices | ends | lookups failed")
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
        for side in (0, 1):
            seen, stack = set(), [(fb, 0)]
            n_choice = n_end = n_fail = 0
            while stack:
                stem, bn = stack.pop()
                if (stem.lower(), bn) in seen: continue
                seen.add((stem.lower(), bn))
                got, err = next_row(L, bn + 1, stem)
                if err: n_fail += 1; continue
                toks = got[1]
                for outcome in range(1, 6):
                    name = pick(toks[(outcome - 1) * 2 + 1].rstrip("\n"), outcome, side)
                    if name in ("EC", "LC", "WC"): n_end += 1; continue
                    nxt = strtok(name, " ")
                    if len(nxt) > 1: n_choice += 1
                    for t in nxt: stack.append((t, bn + 1))
            print("%s | %d | %d | %d | %d | %d" % (btl, side, len(seen), n_choice, n_end, n_fail))

if "--counts" in sys.argv:
    counts("--fix179" in sys.argv); sys.exit(0)

issues = collections.Counter(); notes = []
need = [".nsc", ".scf", ".org", ".ldr", ".udt"]
summary = []
for cmpf in sorted(f for f in camp_files if f.endswith(".cmp")):
    c = ini(os.path.join(CAMP, camp_files[cmpf]))
    btl = c["database"][0]; ebt = c.get("end_battle_text", ["?"])[0]
    stem_cmp = cmpf[:-4]
    if btl.lower()[:-4] != stem_cmp: notes.append("%s: database=%s differs from the .CMP stem" % (cmpf, btl))
    if ebt.lower() != btl.lower()[:-4] + ".txt": notes.append("%s: End_battle_text=%s but 004aa330 opens <btl stem>.txt" % (cmpf, ebt))
    L = lines(os.path.join(CAMP, camp_files[btl.lower()]))
    # raw row checks
    for k, l in enumerate(L):
        raw = l.rstrip("\n").split("\t")
        if not raw[0] or raw[0].startswith("#") or raw[0].startswith("Current"): continue
        if any(f == "" for f in raw[1:11]): issues["row with an empty field (strtok shifts columns)"] += 1; notes.append("%s line %d: empty field %r" % (btl, k + 1, l))
        for j in range(1, 11, 2):
            f = raw[j] if j < len(raw) else ""
            if f.strip() in ("LC", "WC"): issues["LC/WC next field"] += 1
            if f != f.strip(): issues["next field with stray whitespace"] += 1; notes.append("%s line %d: next field %r" % (btl, k + 1, f))
            v = raw[j + 1].strip() if j + 1 < len(raw) else ""
            if v != "99999": issues["value != 99999"] += 1; notes.append("%s line %d: value %r" % (btl, k + 1, v))
    fb = first_battle(L)
    reached, rows_used, depth = set(), set(), 0
    stack = [(fb, 0, 0, ())]  # stem, battlenum before this battle, side, route ((stem, outcome), ...)
    name_of, edges = {}, collections.defaultdict(set)  # state -> full_filename; state -> successor states
    seen = set(); ends = collections.Counter(); dup_names = set()
    while stack:
        stem, bn, side, hist = stack.pop()
        key = (stem.lower(), bn, side)
        if key in seen: continue
        seen.add(key); reached.add(stem.lower()); depth = max(depth, bn + 1)
        for ext in need:
            if (stem + ext).lower() not in scen_files: issues["missing " + ext] += 1; notes.append("%s: %s%s missing" % (btl, stem, ext))
        s = scf(stem)
        if s is None: continue
        fn = s["filename"][0]; cur = fn.rsplit(".", 1)[0] if "." in fn else fn
        if cur.lower() != stem.lower(): issues["SCF filename= stem differs from file stem"] += 1; notes.append("%s: %s.SCF filename=%s" % (btl, stem, fn))
        full = s.get("full_filename", [""])[0]
        name_of[key] = full
        for side_ in ((0, 1) if bn == 0 else (side,)):
            got, err = next_row(L, bn + 1, cur)
            if err: issues["lookup failed"] += 1; notes.append("%s: after %s (battle %d, side %d): %s; route %s" % (btl, stem, bn + 1, side_, err, " -> ".join("%s[%d]" % r for r in hist) or "start")); continue
            k, toks = got
            if toks[0].rstrip("\n").lower() != cur.lower():
                issues["prefix match hit a different row"] += 1; notes.append("%s: %s matched row %r (line %d)" % (btl, cur, toks[0], k + 1))
            rows_used.add(k)
            for outcome in range(1, 6):
                idx = (outcome - 1) * 2 + 1
                if idx >= len(toks): issues["outcome column missing"] += 1; continue
                field = toks[idx].rstrip("\n")
                name = pick(field, outcome, side_)
                if name in ("EC", "LC", "WC"): ends[name] += 1; continue
                if name[:2] == "EC": issues["EC-prefixed name not ended (not exact)"] += 1; notes.append("%s: picked %r" % (btl, name))
                nxt = strtok(name, " ")
                if len(nxt) > 1: issues["choice screen (0x3e3) reached"] += 1
                for t in nxt:
                    stack.append((t, bn + 1, side_, hist + ((stem, outcome),)))
                    edges[key].add((t.lower(), bn + 1, side_))
    # a history slot is reused only if one PATH plays the same full_filename twice: search forward from each state
    dup_names = set()
    for st, nm in name_of.items():
        todo, vis = list(edges[st]), set()
        while todo:
            x = todo.pop()
            if x in vis: continue
            vis.add(x)
            if name_of.get(x) == nm: dup_names.add(nm); break
            todo.extend(edges[x])
    real_rows = [k for k, l in enumerate(L) if l.split("\t")[0] and not l.startswith("#") and not l.startswith("Current")]
    unused = [L[k].split("\t")[0] for k in real_rows if k not in rows_used]
    summary.append((btl, fb, len(reached), depth, dict(ends), unused, sorted(dup_names)))

print("campaign | first battle | stems reached | max battles | ends | unused rows | full_filename played twice on one path (history-slot reuse)")
for r in summary:
    print("%s | %s | %d | %d | %s | %s | %s" % (r[0], r[1], r[2], r[3], r[4], r[5] or "-", r[6] or "-"))
print("\nissue counts:", dict(issues) or "none")
if VERBOSE or len(notes) < 60:
    print("\n".join(notes))
else:
    print("%d notes (use --verbose)" % len(notes))
