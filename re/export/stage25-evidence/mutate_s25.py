"""Mutation check for #93 (trapped strength in the report's Casualties) and #40 (AI elevation term).
Each mutant must fail a test in FILTER."""
import pathlib, re, subprocess, sys
root = pathlib.Path(__file__).resolve().parents[3]
COMBAT = "engine/src/rules/combat.cpp"
AI = "engine/src/rules/ai_planner.cpp"
# name -> [(file, old, new), ...]; every old must occur exactly once.
MUTANTS = {
    "93-no-defender-add": [(COMBAT, "    result.defenderCasualties += result.defenderTrappedStrength;\n", "")],
    "93-no-attacker-add": [(COMBAT, "    result.attackerCasualties += result.attackerTrappedStrength;\n", "")],
    "93-zeroed-men": [(COMBAT, "organizationStrength(u.stat7, u.stat8, aggregateMen(idx)) : 0;", "organizationStrength(u.stat7, u.stat8, u.men) : 0;")],
    "93-raw-men": [(COMBAT, "organizationStrength(u.stat7, u.stat8, aggregateMen(idx)) : 0;", "aggregateMen(idx) : 0;")],
    "93-defender-to-attacker": [(COMBAT, "result.defenderCasualties += result.defenderTrappedStrength;", "result.attackerCasualties += result.defenderTrappedStrength;")],
    "93-primary-only": [(COMBAT, "for (int defenderIdx : defenders) result.defenderTrappedStrength += trappedStrength(defenderIdx);", "result.defenderTrappedStrength += trappedStrength(primaryDefenderIdx);")],
    "40-ranged-no-elev": [(AI, "const int elevation = elevationAt(mapCtx, hexId);", "const int elevation = 0;")],
    "40-ranged-elev-x5": [(AI, "int score = ((elevation + firingRichness * 5) * 2 + coverPrepared) * 5 +", "int score = ((firingRichness * 5) * 2 + coverPrepared) * 5 + elevation * 5 +")],
    "40-melee-no-elev": [(AI, " + elevationAt(mapCtx, hexId) * 3;", ";")],
    "40-melee-x20": [(AI, " + elevationAt(mapCtx, hexId) * 3;", " + elevationAt(mapCtx, hexId) * 20;")],
}
FILTER = "[stage25],*00462190 reads each unit's men before the port's early removal*"
results = {}
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for edits in MUTANTS.values() for f, _, _ in edits}
originals = {f: (root / f).read_text() for f in files}
def baseline(filt):
    """The clean tree must pass with a non-empty match, or every 'killed' is vacuous."""
    subprocess.run(build, check=True, capture_output=True)
    ls = subprocess.run([str(root / "build/cwg2_tests"), filt, "--list-tests"], capture_output=True, text=True).stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, "filter matches no tests"
    assert subprocess.run([str(root / "build/cwg2_tests"), filt], capture_output=True).returncode == 0, "clean tree fails"
    print(f"baseline: {n} test cases pass")
baseline(FILTER)
try:
    for name, edits in MUTANTS.items():
        texts = dict(originals)
        for f, old, new in edits:
            assert texts[f].count(old) == 1, (name, f)
            texts[f] = texts[f].replace(old, new)
        for f, _, _ in edits: (root / f).write_text(texts[f])
        b = subprocess.run(build, capture_output=True)
        for f, _, _ in edits: (root / f).write_text(originals[f])
        if b.returncode != 0:
            results[name] = "BUILD FAIL"; continue
        t = subprocess.run([str(root / "build/cwg2_tests"), FILTER], capture_output=True)
        results[name] = "killed" if t.returncode != 0 else "SURVIVED"
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
for k, v in results.items(): print(f"{k}: {v}")
sys.exit(0 if all(v == "killed" for v in results.values()) else 1)
