"""Mutation check for Stage 38 lane B: #108's held-hex accrual 0045a8a0, the drift 0045a960, the enemy scan
0045aa70, their place in the half end (closeHalf before checkBattleEnd; none on an elimination end), the day test,
and the report's VP rows.
Each mutant must fail one of the filtered tests.
Usage: mutate_s38_b.py <worktree root> [mutant-name ...]   (no names: every mutant)
CWG2_DATA must point at the game data, or a corpus case skips (the baseline refuses a skip).
Results append to mutate_s38_b.log."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
VP = "engine/src/rules/vp_accrual.cpp"
TURN = "engine/src/rules/turn.cpp"
SCREEN = "engine/src/shell/screens/battle_screen.cpp"
REPORT = "engine/src/shell/screens/report_screen.cpp"

CLOSE = """    std::vector<ArrivalInfo> endingSideArrivals;
    if (!eitherSideEliminated(model_.state))
        endingSideArrivals = TurnController::closeHalf(model_.state, input_.ruleTables(),
                                                       TurnController::isDayHalf(ctx.paths, model_.set.info, model_.state));
"""
CHECK = """    const BattleEndResult end = TurnController::checkBattleEnd(model_.state, totalTurns);
    if (end.over) {
        openEndgameReport(ctx, end, totalTurns);
        return;
    }
"""
ARRIVE = "    std::vector<ArrivalInfo> arrivals = arriveReinforcements(state, endingSide, state.turn, tables);\n"
ACCRUE = "    accrueHeldHexVp(state, tables.map, endingSide, dayHalf);\n"
INC = "        v += std::min(ceilAwaySlack(double(v) * double(state.vpRules.hold)), kDriftIncrementCap);\n"
DEC = "        for (int& v : pair) v = std::max(v - 1, 0);  // 45aa4d..45aa54\n"
DAY = "    return turnSchedulePeriod(paths, turnScheduleIndex(paths, info, state.turn)) == 0;"

F = "*0045a*,*closeHalf*,*00430c70*,*isDayHalf*,#108*,*VP row*"
MUTANTS = {
    "elimination-accrues": (F, [(SCREEN, "    if (!eitherSideEliminated(model_.state))\n", "")]),
    "elimination-own-side-only": (F, [(TURN, "    return !sideHasLivingUnits(state, 0) || !sideHasLivingUnits(state, 1);",
                                       "    return !sideHasLivingUnits(state, state.currentSide);")]),
    "end-turn-keeps-undo": (F + ",End Turn clears undo*", [(SCREEN, "    undo_.clear();\n    hud_.setUndoEnabled(false);\n    // An elimination end", "    // An elimination end")]),
    "check-before-accrual": (F, [(SCREEN, CLOSE, ""), (SCREEN, CHECK, CHECK + CLOSE)]),
    "accrual-before-arrivals": (F, [(TURN, ACCRUE, ""), (TURN, ARRIVE, ACCRUE + ARRIVE)]),
    "drift-any-period": (F, [(VP, "    if (!dayHalf) return;  // 45a963..45a977: TURNTIME column 2 != 0\n", "")]),
    "day-is-not-night": (F, [(TURN, DAY, DAY.replace("== 0", "!= 1"))]),
    "accrual-without-drift": (F, [(VP, "            driftHexVp(state, map, hexId, side, dayHalf);   // 45a8f3\n", "")]),
    "radius-exclusive": (F, [(VP, "colRowDistance(c, r, col, row, cols) > radius", "colRowDistance(c, r, col, row, cols) >= radius")]),
    "any-occupant": (F, [(VP, "occupants.front()", "occupants.back()")]),
    "increment-rounds-half": (F, [(VP, INC, INC.replace("ceilAwaySlack(", "roundHalfAway("))]),
    "increment-exact-0.025": (F, [(VP, INC, INC.replace("double(state.vpRules.hold)", "0.025"))]),
    "increment-cap-6": (F, [(VP, "constexpr int kDriftIncrementCap = 5;", "constexpr int kDriftIncrementCap = 6;")]),
    "overflow-on-sum": (F, [(VP, "        if (v > kDriftOverflow) v = kDriftOverflowValue;\n",
                             "        if (pair[0] + pair[1] > kDriftOverflow) v = kDriftOverflowValue;\n")]),
    "decrement-no-floor": (F, [(VP, DEC, DEC.replace("std::max(v - 1, 0)", "v - 1"))]),
    "scan-counts-supply": (F, [(VP, "supplyFlagSum(*hex) > 0 || ", "")]),
    "endgame-row-vpAccrued": (F, [(REPORT, "inputs_.vpFromHexes[0], inputs_.vpFromHexes[1]",
                                   "inputs_.vpAccrued[0], inputs_.vpAccrued[1]")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s38_b.log"), "a")
def say(line):
    print(line); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), filt]
def baseline(filt):
    """The clean tree must pass with a non-empty match, or every 'killed' is vacuous."""
    ls = subprocess.run(tests(filt) + ["--list-tests"], capture_output=True, text=True).stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(tests(filt), capture_output=True, text=True)
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r} (CWG2_DATA?)"
    say(f"baseline {filt}: {n} test cases pass")
say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {subprocess.run(['git', '-C', str(root), 'rev-parse', '--short', 'HEAD'], capture_output=True, text=True).stdout.strip()}")
subprocess.run(build, check=True, capture_output=True)
for filt in dict.fromkeys(MUTANTS[n][0] for n in names): baseline(filt)
results = {}
try:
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
            t = subprocess.run(tests(filt), capture_output=True, text=True)
            failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
