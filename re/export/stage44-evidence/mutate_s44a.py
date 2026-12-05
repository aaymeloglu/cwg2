"""Mutation check for Stage 44 lane A: the flee movement (#45). Each mutant must fail a test under its filter.
Usage: mutate_s44a.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a scratch worktree with its own build/. Results append to mutate_s44a.log."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

COST = "engine/src/rules/movement_cost.cpp"
FLOW = "engine/src/rules/movement_flow.cpp"

F = "[stage44]"
SEED = "transFx, toHexId, &TerrFxRow::flee);"
EXCL = "            if (attack && (next == attack->attackerHex || next == attack->defenderHex)) step = kBlockedMoveCost;\n"
KEY = "const std::pair<int, int> key{cost, sequence++};"
DEBIT = "unit.mp = mpAfterDebit(unit.mp, cost);"
ZOC = "if (!fullMp || mp < *fullMp || hexDistance(toHexId, unit.hexId) > 1) flee = 0;"
SKIP = "        if (cost != 0) {\n"
SOURCE = "            takeStepHex(state, tables.map, to, unit.side, nullptr);\n        }\n        from = to;\n"
HEXSIDE = "!seed.resolved || !hexsideAdmits(unit, unitTypes, map, fromHexId, toHexId) ||"
ABATIS = "            else if (row->contig == 888)\n                folded += 2;\n"
RESTORE = "flee = folded < 1 ? seed.total : folded;"
OPERAND = "int step = fleeEdgeCost(state, unitIdx, hexId, next, unit.mp - cost, tables);"
MUTANTS = {
    # 00414e30's +0x1c, not Move's +0x10 (45c51b, 0045e900's flee arm)
    "move-for-flee": (F, [(COST, SEED, SEED.replace("::flee", "::move"))]),
    # 45e7c0..45e7d9: a step into either combat hex during an attack
    "combat-hex-exclusion-dropped": (F, [(FLOW, EXCL, "")]),
    # 0045e340: equal costs in insertion order, not by hex id (#231 owns the ordinary flood's)
    "tie-by-hex-id": (F, [(FLOW, KEY, KEY.replace("sequence++", "hexId"))]),
    # 45c665: MP 1 collapses to 0 after the debit
    "no-collapse": (F, [(FLOW, DEBIT, "unit.mp -= cost;")]),
    # 41515d: both hexes ZOC with MP < UNITTYPE MP (or two hexes from +0x8c) zero Flee
    "zoc-zero-dropped": (F, [(COST, ZOC, "(void)fullMp;")]),
    # 45c5ab..45c5d2: a zero-cost step is skipped, not a stop
    "zero-cost-stops": (F, [(FLOW, SKIP, "        if (cost == 0) break;\n        {\n")]),
    # the next pair's S is path[i+1] even when the unit was left behind (45c443..45c455)
    "skip-source-is-live-hex": (F, [(FLOW, SOURCE, SOURCE.replace("from = to;", "from = unit.hexId;"))]),
    # 414e9e: 00415520 before 00415680
    "hexside-dropped": (F, [(COST, HEXSIDE, "!seed.resolved ||")]),
    # 00414b30: an 888 row adds 2 whether or not it is the road's
    "abatis-fold-dropped": (F, [(COST, ABATIS, "")]),
    # 41508c..415099: a fold below 1 restores the seed
    "road-restore-dropped": (F, [(COST, RESTORE, "flee = folded;")]),
    # 45e785..45e794: +0xa0 holds MP - cost so far for the edge, not the live MP
    "zoc-operand-live-mp": (F, [(FLOW, OPERAND, OPERAND.replace("unit.mp - cost", "unit.mp"))]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s44a.log"), "a")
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane A)")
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
            failed = sorted(set(re.findall(r"^(/\S+\.(?:cpp|h)):\d+: FAILED", t.stdout, re.M)))
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
