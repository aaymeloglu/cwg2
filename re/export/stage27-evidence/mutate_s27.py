"""Mutation check for #99 (CR 1 setup's stat9 refresh in resolveAttack). Each mutant must fail a test in FILTER.
Usage: mutate_s27.py <worktree root>   (CWG2_DATA must point at the game data, or the corpus cases skip)"""
import os, pathlib, re, subprocess, sys
root = pathlib.Path(sys.argv[1]).resolve()
COMBAT = "engine/src/rules/combat.cpp"
DEF = "    for (int defenderIdx : defenders) refreshUnitMorale(state, defenderIdx, tables);\n"
ATT = "    refreshUnitMorale(state, attackerIdx, tables);\n    // The Firepower row's \"before\" sums"
BOTH = DEF + "    refreshUnitMorale(state, attackerIdx, tables);\n"
SAMPLE = "    const FirepowerRowSums firepowerBefore = reportFirepowerSums(in, defenders);\n"
# name -> [(file, old, new), ...]; every old must occur exactly once.
MUTANTS = {
    "99-no-defender-refresh": [(COMBAT, DEF, "")],
    "99-no-attacker-refresh": [(COMBAT, ATT, "    // The Firepower row's \"before\" sums")],
    "99-primary-defender-only": [(COMBAT, DEF, "    if (!defenders.empty()) refreshUnitMorale(state, defenders[0], tables);\n")],
    "99-attacker-needs-a-defender": [(COMBAT, ATT, "    if (!defenders.empty()) refreshUnitMorale(state, attackerIdx, tables);\n    // The Firepower row's \"before\" sums")],
    "99-refresh-after-sample": [(COMBAT, BOTH, ""), (COMBAT, SAMPLE, SAMPLE + BOTH)],
    "99-melee-only": [(COMBAT, BOTH, "    if (isMeleeDispatch(result.dispatch)) {\n" + BOTH + "    }\n")],
    "99-ranged-only": [(COMBAT, BOTH, "    if (!isMeleeDispatch(result.dispatch)) {\n" + BOTH + "    }\n")],
    # Option (b) of the Stage 26 pins: the row reads a refreshed stat9 but the attacker's record keeps the old one.
    "99-attacker-row-only": [(COMBAT, BOTH, "    const int carriedStat9 = state.units[size_t(attackerIdx)].stat9;\n" + BOTH),
                             (COMBAT, SAMPLE, SAMPLE + "    state.units[size_t(attackerIdx)].stat9 = carriedStat9;\n")],
}
FILTER = "[stage27]"
results = {}
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for edits in MUTANTS.values() for f, _, _ in edits}
originals = {f: (root / f).read_text() for f in files}
def baseline(filt):
    """The clean tree must pass with a non-empty match, or every 'killed' is vacuous."""
    subprocess.run(build, check=True, capture_output=True)
    ls = subprocess.run([str(root / "build/cwg2_tests"), filt, "--list-tests"], capture_output=True, text=True).stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, "filter matches no tests"
    run = subprocess.run([str(root / "build/cwg2_tests"), filt], capture_output=True, text=True)
    assert run.returncode == 0, "clean tree fails"
    assert "skipped" not in run.stdout, "a case skipped (CWG2_DATA?)"
    print(f"baseline: {n} test cases pass")
baseline(FILTER)
try:
    for name, edits in MUTANTS.items():
        texts = dict(originals)
        for f, old, new in edits:
            assert texts[f].count(old) == 1, (name, f, old)
            texts[f] = texts[f].replace(old, new)
        for f, _, _ in edits: (root / f).write_text(texts[f])
        b = subprocess.run(build, capture_output=True)
        for f, _, _ in edits: (root / f).write_text(originals[f])
        if b.returncode != 0:
            results[name] = "BUILD FAIL"; continue
        t = subprocess.run([str(root / "build/cwg2_tests"), FILTER], capture_output=True, text=True)
        failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
        results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
for k, v in results.items(): print(f"{k}: {v}")
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
