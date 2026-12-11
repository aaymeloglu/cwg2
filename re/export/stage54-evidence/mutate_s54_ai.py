"""Mutation check for Stage 54 lane ai: the AI move fallbacks' distance tie-break (#267) and the routed
unit's order gate (#116).
Each mutant must fail a test under its filter.
Usage: mutate_s54_ai.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s54_ai.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

DRIVER = "engine/src/shell/screens/ai_turn_driver.cpp"
PLANNER = "engine/src/rules/ai_planner.cpp"
F = "[stage54]"
TIE = "        if (d < bestDist || (d == bestDist && (t < bestTie || (t == bestTie && hex < best)))) {\n"
GATE = "    if (isRouted(*unit)) {\n"
SELECT = "    if (isRouted(*unit)) {\n        screen_.aiSelectUnit(order.unitNum);\n"
EMIT = "        // runs (#116, ai_turn_driver.cpp dispatchOrder).\n"
def gate_for(*acts):
    return "    if (isRouted(*unit) && (" + " || ".join(f"order.action == AiAction::{a}" for a in acts) + ")) {\n"
BAND = "        if (d < minDist || d > maxDist) continue;\n"

MUTANTS = {
    # #267: equally near hexes go to the one nearest the tie hex, then the lowest hex id
    "tie-iteration-order": (F, [(DRIVER, TIE, "        if (d < bestDist) {\n")]),
    "tie-hex-id-only": (F, [(DRIVER, TIE, "        if (d < bestDist || (d == bestDist && hex < best)) {\n")]),
    "tie-farthest-from-tie-hex": (F, [(DRIVER, TIE, TIE.replace("t < bestTie", "t > bestTie"))]),
    "tie-highest-id": (F, [(DRIVER, TIE, TIE.replace("hex < best", "hex > best"))]),
    "tie-last-seen": (F, [(DRIVER, TIE, "        if (d < bestDist || (d == bestDist && t <= bestTie)) {\n")]),
    # the band: tryRelocate never picks the unit's own hex, and stays within two hexes
    "band-no-min": (F, [(DRIVER, BAND, "        if (d > maxDist) continue;\n")]),
    "band-no-max": (F, [(DRIVER, BAND, "        if (d < minDist) continue;\n")]),
    # #116: every order of a routed unit only selects it
    "routed-gate-gone": (F, [(DRIVER, GATE, "    if (false) {\n")]),
    "routed-gate-no-select": (F, [(DRIVER, SELECT, "    if (isRouted(*unit)) {\n")]),
    "routed-gate-moves-only": (F, [(DRIVER, GATE, gate_for("kMoveToCombatLine", "kMoveToScoredHex", "kMoveAdjacent"))]),
    "routed-gate-attacks-only": (F, [(DRIVER, GATE, gate_for("kAttack", "kAttackVariant", "kAttackAtScoredHex", "kAttackNearbyTarget"))]),
    "planner-drops-routed-moves": (F, [(PLANNER, EMIT, EMIT + "        if (isRouted(state.units[size_t(unitIdx)]) && order->action == AiAction::kMoveToScoredHex) continue;\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s54_ai.log"), "a")
def say(line):
    print(line, flush=True); log.write(line + "\n"); log.flush()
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head}: {' '.join(only) or 'every mutant'}")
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
