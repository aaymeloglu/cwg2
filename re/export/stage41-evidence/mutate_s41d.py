"""Mutation check for Stage 41 lane D: the delta tables (#202), growth's inputs, growth 004aab80
(#190 #194 #206) and its hook at the hospital report's done. Each mutant must fail a test under its
filter. Usage: mutate_s41d.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s41d.log. Run with CWG2_DATA set:
the corpus cases must not skip. The [stage41-merge] resume test is outside every filter."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

G = "engine/src/rules/campaign_growth.cpp"
I = "engine/src/rules/campaign_interlude.cpp"
FLOW = "engine/src/shell/campaign_flow.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"

F = "[stage41]"
FH = "[stage41],[stage39]"  # the BULLRUN headless chain checks growth's inputs
GROW_ORDER = "        growStat(n, l.u7, d.u7);\n        growStat(n, l.u8, d.u8);\n        growStat(n, l.u6, d.u6);\n"
DONE = "    growEndedBattle(*ctx.campaign);\n"
MUTANTS = {
    # D1: the hospital pass's rows (#202)
    "heal-delta-dropped": (F, [(I, "            delta(i).heal = d;\n", "")]),
    "promotion-delta-dropped": (F, [(I, "                ++*gain;\n", "")]),
    # D2: growth's inputs
    "lyear-not-zero-based": (FH, [(BATTLE, "model_.set.info.lastTurn.year - kScfYearBase", "model_.set.info.lastTurn.year")]),
    "turns-not-carried": (FH, [(BATTLE, "kScfYearBase, endTotalTurns_}", "kScfYearBase, 0}")]),
    # D3: #194 (ii), the averaging, and the +0x9c test that stays
    "194-corps-raw": (F, [(G, "        if (in_.scenarioLevel == kBrigadeScale && level == kCorps) return averaged(o, kBrigade, 0);  // 004ab390\n", "")]),
    "194-division-raw": (F, [(G, "        if (in_.scenarioLevel == kRegimentScale && level == kDivision) return averaged(o, kRegiment, 1);  // 004ab430\n", "")]),
    "attached-test-dropped": (F, [(G, "level == kDivision && attached[size_t(i)])", "level == kDivision)")]),
    # ancestors resolve by the last org holding the id
    "ancestor-first-match": (F, [(G, "last[army_.orgs[size_t(j)].id] = j;", "last.emplace(army_.orgs[size_t(j)].id, j);")]),
    # only the org's commander rolls (o +0x64 == the leader)
    "commander-gate-off": (F, [(G, "        if (s_.orgs[size_t(o)].commanderIdx != i) return;\n", "")]),
    # the strict loss thresholds
    "loss-20-inclusive": (F, [(G, "        if (loss > 20) step -= 1;", "        if (loss >= 20) step -= 1;")]),
    "loss-40-inclusive": (F, [(G, "        if (loss > 40) step -= 1;", "        if (loss >= 40) step -= 1;")]),
    # #190's gate
    "190-gate-off": (F, [(G, "            if (!fought[size_t(j)]) continue;\n", "")]),
    "190-no-ancestors": (F, [(G, "                    fought[size_t(a)] = true;\n", "                    (void)a;\n")]),
    "190-brigade-any-scale": (F, [(G, "(k == 2 && in_.scenarioLevel != kRegimentScale)", "false")]),
    # #206: the pair and its fallback
    "206-pair-ignored": (F, [(G, "const bool pair = size_t(j) < men_.size() && men_[size_t(j)].start > 0;", "const bool pair = false;")]),
    "206-zero-start-read": (F, [(G, "men_[size_t(j)].start > 0;", "men_[size_t(j)].start >= 0;")]),
    # the T index, the < 30 clamp, the draw order
    "t-index": (F, [(G, "g.side * 5 + in_.lyear", "in_.lyear * 2 + g.side")]),
    "short-clamp-at-30": (F, [(G, "totalTurns < kShortBattleTurns", "totalTurns <= kShortBattleTurns")]),
    "draw-order-u6-first": (F, [(G, GROW_ORDER, "        growStat(n, l.u6, d.u6);\n        growStat(n, l.u7, d.u7);\n        growStat(n, l.u8, d.u8);\n")]),
    # the delta adds
    "leader-delta-assigned": (F, [(G, "        delta += grown - stat;", "        delta = grown - stat;")]),
    "org-f10-delta-assigned": (F, [(G, "        d.f10 += f10 - g.f10;", "        d.f10 = f10 - g.f10;")]),
    "org-f9-delta-assigned": (F, [(G, "        d.f9 += f9 - g.f9;", "        d.f9 = f9 - g.f9;")]),
    # D4: once, at the done
    "done-skips-growth": (F, [(FLOW, DONE, "")]),
    "done-grows-twice": (F, [(FLOW, DONE, DONE + DONE)]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s41d.log"), "a")
def say(line):
    print(line); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), filt]
def baseline(filt):
    """The clean tree must pass with a non-empty match and no skip, or every 'killed' is vacuous."""
    ls = subprocess.run(tests(filt) + ["--list-tests"], capture_output=True, text=True, errors="replace").stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(tests(filt), capture_output=True, text=True, errors="replace")
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r}"
    say(f"baseline {filt}: {n} test cases pass")
results = {}
try:
    head = git("rev-parse", "--short", "HEAD").stdout.strip()
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane D)")
    subprocess.run(build, check=True, capture_output=True)
    for filt in dict.fromkeys(MUTANTS[n][0] for n in names): baseline(filt)
    for name in names:
        filt, edits = MUTANTS[name]
        texts = dict(originals)
        for f, old, new in edits:
            assert texts[f].count(old) == 1, (name, f, old)
            texts[f] = texts[f].replace(old, new)
        for f, _, _ in edits: (root / f).write_text(texts[f])
        b = subprocess.run(build, capture_output=True)
        for f, _, _ in edits: (root / f).write_text(originals[f])
        if b.returncode != 0:
            results[name] = "BUILD FAIL"
        else:
            t = subprocess.run(tests(filt), capture_output=True, text=True, errors="replace")
            failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
