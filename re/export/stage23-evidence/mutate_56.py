"""Mutation check for the #56 commanding-HQ gates. Each mutant must fail a #56 test."""
import pathlib, re, subprocess, sys
root = pathlib.Path(__file__).resolve().parents[3]
LR = "engine/src/rules/leader_replacement.cpp"
ORDERS = "engine/src/rules/orders.cpp"
RETREAT = "engine/src/rules/retreat.cpp"
COMBAT = "engine/src/rules/combat.cpp"
ROLLER = "engine/src/rules/stat_roller.cpp"
BUILD = "engine/src/rules/battle_state.cpp"
RESTORE = "engine/src/shell/battle_restore.cpp"
WALK = "    for (const auto* units : {&s.units, &s.pendingReinforcements})\n        for (const BattleUnit& u : *units)\n            if ((u.orgIdx"
# name -> [(file, old, new), ...]; every old must occur exactly once.
MUTANTS = {
    "distance-lt-3": [(LR, "unit.hexId) <= 3", "unit.hexId) < 3")],
    "distance-le-4": [(LR, "unit.hexId) <= 3", "unit.hexId) <= 4")],
    "no-formation-test": [(LR, " && partner->formation == 1;", ";")],
    "always-corps": [(LR, "s.scenarioLevel == 2 ? 0 : 1", "0")],
    "always-division": [(LR, "s.scenarioLevel == 2 ? 0 : 1", "1")],
    "own-org-not-none": [(LR, "    if (ancestor == unit.orgIdx) return nullptr;\n", "")],
    "unresolved-gives-none": [(LR, "        if (s.orgs[o].id == ancestorId) return int(o);\n    return 0;",
                               "        if (s.orgs[o].id == ancestorId) return int(o);\n    return -1;")],
    "no-f22": [(LR, "(u.orgIdx == ancestor || u.attachedOrgIdx == ancestor)", "u.orgIdx == ancestor")],
    "removed-counts": [(LR, " && !s.removedFromRoster(u) &&", " &&")],
    "first-roster-wins": [(LR, "u.rosterIndex > partner->rosterIndex", "u.rosterIndex < partner->rosterIndex")],
    "no-pending": [(LR, WALK, WALK.replace("{&s.units, &s.pendingReinforcements}", "{&s.units}"))],
    "settle-no-3x": [(ORDERS, "hqNearInLine ? 3.0 : 2.0", "2.0")],
    "settle-3x-at-0": [(ORDERS, "difficulty == 0 ? 2.5 : hqNearInLine ? 3.0 : 2.0", "hqNearInLine ? 3.0 : difficulty == 0 ? 2.5 : 2.0")],
    "recovery-no-15": [(ORDERS, "StatDamageMode::kAdd, hqNearInLine, unit.stat10", "StatDamageMode::kAdd, false, unit.stat10")],
    "found-branch-no-15": [(RETREAT, "commandingHqNearInLine(state, unit), unit.stat10", "false, unit.stat10")],
    "flag0-gets-15": [(ROLLER, "(mode != StatDamageMode::kSubtract && hqNearInLine)", "hqNearInLine"),
                      (COMBAT, "/*hqNearInLine=*/false, unit.stat10, unit.stat11,\n                                               leaderU7For(state, unit));\n    // g_FormulaSeverityCap",
                       "commandingHqNearInLine(state, unit), unit.stat10, unit.stat11,\n                                               leaderU7For(state, unit));\n    // g_FormulaSeverityCap")],
    "build-drops-level": [(BUILD, "    st.scenarioLevel = set.info.level;\n", "")],
    "restore-drops-level": [(RESTORE, "    state.scenarioLevel = authored.scenarioLevel;  // not saved\n", "")],
}
FILTER = "*#56*,corpus: buildBattleState over every scenario*"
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
