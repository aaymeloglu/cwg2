"""Mutation check for #97 (the report's Firepower row). Each mutant must fail a test in FILTER.
Usage: mutate_s26.py <worktree root>"""
import pathlib, re, subprocess, sys
root = pathlib.Path(sys.argv[1]).resolve()
COMBAT = "engine/src/rules/combat.cpp"
STEPS = "engine/src/rules/attack_steps.cpp"
MELEE = "engine/src/rules/melee_resolution.cpp"
# name -> [(file, old, new), ...]; every old must occur exactly once.
MUTANTS = {
    "97-zeroed-men": [(STEPS, "in.rolls.difficulty,\n                                              menHeldAtTail(in, idx)) * scale);", "in.rolls.difficulty) * scale);")],
    "97-primary-only": [(STEPS, "for (int defenderIdx : defenders) sums.defenders += term(defenderIdx);", "if (!defenders.empty()) sums.defenders = term(defenders[0]);")],
    "97-level3-ignored": [(STEPS, "in.state.scenarioLevel == 3 ? 0.05 : 0.01", "0.01")],
    "97-level-swapped": [(STEPS, "in.state.scenarioLevel == 3 ? 0.05 : 0.01", "in.state.scenarioLevel == 3 ? 0.01 : 0.05")],
    "97-attacker-in-defenders": [(STEPS, "sums.attacker = term(in.attackerIdx);", "sums.attacker = term(in.attackerIdx); sums.defenders = sums.attacker;")],
    "97-no-before": [(COMBAT, "result.defenderFirePowerDelta = firepowerAfter.defenders - firepowerBefore.defenders;", "result.defenderFirePowerDelta = firepowerAfter.defenders;")],
    "97-sides-swapped": [(COMBAT, "result.defenderFirePowerDelta = firepowerAfter.defenders - firepowerBefore.defenders;", "result.defenderFirePowerDelta = firepowerAfter.attacker - firepowerBefore.attacker;")],
    "97-melee-sample-after-refresh": [(MELEE, "    ctx.in.firepowerAfter = reportFirepowerSums(ctx.in, ctx.defenders);\n", "")],
    "97-short-sample-after-refresh": [(COMBAT, "        if (attacker.men > 0) refreshUnitMorale(state, attackerIdx, tables);\n    }\n", "        if (attacker.men > 0) refreshUnitMorale(state, attackerIdx, tables);\n        result.attackerFirePowerDelta = reportFirepowerSums(in, defenders).attacker - firepowerBefore.attacker;\n    }\n")],
    "97-truncate-not-round": [(STEPS, "        return roundHalfAway(unitFireEstimate(", "        return (unitFireEstimate(")],
}
FILTER = "[stage26]"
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
