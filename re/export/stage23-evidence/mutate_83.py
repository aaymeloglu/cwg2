"""Mutation check for the #83 sweep-delete battle end. Each mutant must fail a #83 test."""
import pathlib, re, subprocess, sys
root = pathlib.Path(__file__).resolve().parents[3]
ORDERS = "engine/src/rules/orders.cpp"
TURN = "engine/src/rules/turn.cpp"
SCREEN = "engine/src/shell/screens/battle_screen.cpp"
GATE = "if (!sideHasLivingUnits(state, state.units[i].side)) result.sideEliminated = true;"
HOOK = "if (beforeNewSideStart && beforeNewSideStart(state)) {"
MUTANTS = {
    "no-elimination-report": (ORDERS, GATE, "(void)0;"),
    "test-other-side": (ORDERS, GATE, GATE.replace("state.units[i].side)", "1 - state.units[i].side)")),
    "report-on-any-delete": (ORDERS, GATE, "result.sideEliminated = true;"),
    "endHalf-ignores-hook": (TURN, HOOK, "if (beforeNewSideStart) beforeNewSideStart(state); if (false) {"),
    "endHalf-bare-emptiness": (TURN, HOOK,
        "if (beforeNewSideStart) beforeNewSideStart(state); if (!sideHasLivingUnits(state, state.currentSide)) {"),
    "end-but-run-004c02d0": (TURN, "        return result;\n    }\n",
        "        result.arrivals = arriveReinforcements(state, state.currentSide, state.turn, tables);\n"
        "        resetUnitsForNewTurn(state, unitTypes);\n        return result;\n    }\n"),
    "wrong-winner": (TURN, "BattleEndReason::kOwnEliminated, 1 - state.currentSide}",
                     "BattleEndReason::kOwnEliminated, state.currentSide}"),
    "screen-ignores-end": (SCREEN, "    if (result.battleEnd.over) {\n        openEndgameReport(ctx, result.battleEnd, totalTurns);\n        return;\n    }\n", ""),
}
results = {}
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
originals = {f: (root / f).read_text() for f in {ORDERS, TURN, SCREEN}}
def baseline(filt):
    """The clean tree must pass with a non-empty match, or every 'killed' is vacuous."""
    subprocess.run(build, check=True, capture_output=True)
    ls = subprocess.run([str(root / "build/cwg2_tests"), filt, "--list-tests"], capture_output=True, text=True).stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, "filter matches no tests"
    assert subprocess.run([str(root / "build/cwg2_tests"), filt], capture_output=True).returncode == 0, "clean tree fails"
    print(f"baseline: {n} test cases pass")
baseline("*#83*")
try:
    for name, (f, old, new) in MUTANTS.items():
        assert originals[f].count(old) == 1, name
        (root / f).write_text(originals[f].replace(old, new))
        b = subprocess.run(build, capture_output=True)
        (root / f).write_text(originals[f])
        if b.returncode != 0:
            results[name] = "BUILD FAIL"; continue
        t = subprocess.run([str(root / "build/cwg2_tests"), "*#83*"], capture_output=True)
        results[name] = "killed" if t.returncode != 0 else "SURVIVED"
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
for k, v in results.items(): print(f"{k}: {v}")
sys.exit(0 if all(v == "killed" for v in results.values()) else 1)
