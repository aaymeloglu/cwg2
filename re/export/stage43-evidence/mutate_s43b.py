"""Mutation check for Stage 43 lane B: the after-combat Supply row (#210) and the early-finish direction (#211).
Each mutant must fail a test under its filter.
Usage: mutate_s43b.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s43b.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

TURN = "engine/src/rules/turn.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"

ROW_FILTER = "*combat-result modal*,*buildAttackResultModal*"
EF_FILTER = "*earlyFinishDirection*,*#211*,*resume*"

ROW = '    t.rows.push_back({"Supply", {signedField(result.supplyCaptured[0]), signedField(result.supplyCaptured[1])}});\n'
SIDE0 = "    if (sideHasLivingUnits(state, 0)) favoured = 0;       // 430e94: 00475680(0)\n"
SIDE1 = "    else if (sideHasLivingUnits(state, 1)) favoured = 1;  // 430ea1: 00475680(1)\n"
NONE = "    if (favoured < 0) return EarlyFinish::kNotEarly;      // both rosters empty: a0 = a1 = 0 (430e94..430ec8)\n"
PERSPECTIVE = "    return favoured == side ? EarlyFinish::kFavorsSide : EarlyFinish::kFavorsEnemy;\n"
GRADE = ("    const EarlyFinish ef = end.reason == BattleEndReason::kTurnLimit\n"
         "                               ? EarlyFinish::kNotEarly\n"
         "                               : earlyFinishDirection(model_.state, model_.playerSide);\n")
OLD_GRADE = ("    EarlyFinish ef = EarlyFinish::kNotEarly;\n"
             "    if (end.reason != BattleEndReason::kTurnLimit)\n"
             "        ef = (end.winningSide == model_.playerSide) ? EarlyFinish::kFavorsSide\n"
             "                                                    : EarlyFinish::kFavorsEnemy;\n")
RAW_SCAN = ("    auto rawHas = [&](int s) {\n"
            "        for (const BattleUnit& bu : state.units) if (bu.side == s) return true;\n"
            "        return false;\n"
            "    };\n"
            "    if (rawHas(0)) favoured = 0;\n"
            "    else if (rawHas(1)) favoured = 1;\n")
MUTANTS = {
    # B1: 0048fb20 prints [0x6026cc] Attacker, [0x6026d0] Defender
    "row-columns-swapped": (ROW_FILTER, [(BATTLE, ROW, ROW.replace("[0]", "[X]").replace("[1]", "[0]").replace("[X]", "[1]"))]),
    "row-supply-cost-restored": (ROW_FILTER, [(BATTLE, ROW, '    t.rows.push_back({"Supply", {signedField(-result.supplyCost), signedField(0)}});\n')]),
    # B2: 00430da0's 00475680(0) then (1)
    "gradeBattle-winningSide-restored": (EF_FILTER, [(BATTLE, GRADE, OLD_GRADE)]),
    "both-empty-nudge-restored": (EF_FILTER, [(TURN, NONE, "    if (favoured < 0) favoured = 1 - state.currentSide;\n")]),
    "side-order-swapped": (EF_FILTER, [(TURN, SIDE0 + SIDE1,
                                        "    if (sideHasLivingUnits(state, 1)) favoured = 1;\n"
                                        "    else if (sideHasLivingUnits(state, 0)) favoured = 0;\n")]),
    "perspective-flipped": (EF_FILTER, [(TURN, PERSPECTIVE, PERSPECTIVE.replace("==", "!="))]),
    "raw-units-scan": (EF_FILTER, [(TURN, SIDE0 + SIDE1, RAW_SCAN)]),
    "turn-limit-asks-direction": (EF_FILTER, [(BATTLE, GRADE,
                                               "    const EarlyFinish ef = earlyFinishDirection(model_.state, model_.playerSide);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s43b.log"), "a")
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane B)")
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
