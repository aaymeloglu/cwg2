"""Mutation check for Stage 53 lane result: the result screen's side in hotseat (#259) and the half-start
sweep's flights behind the handover (#261). Each mutant must fail a test under its filter.
Usage: mutate_s53_result.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s53_result.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

HDR = "engine/src/shell/screens/battle_screen.h"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"

R = "[stage53],Stage 39*"
F = "[stage53]"

SIDE = "    int resultSideFlag() const { return hotseat() ? 1 - model_.state.firstPlayer : model_.playerSide; }\n"
GRADE = "    endGrade_ = computeBattleOutcome(model_.state.vpAccrued, endSide_, model_.state.turn, totalTurns, ef);\n"
EF = "                               : earlyFinishDirection(model_.state, endSide_);\n"
COLUMN = "    r.column = outcomeColumn(endGrade_ ? endGrade_->tier : 3, endSide_);\n"
SETTLE = "        settleCapturedWeapons(model_.state, endSide_, endTotalTurns_, endEarlyFinish_);\n"
INSIDE = "    in.side = endSide_;\n"
QUEUE = "    if (!sweepRoutFlights_.empty()) modalQueue_.emplace_back(std::move(sweepRoutFlights_));\n"
NOTICES = "    queueRoutNotices(sweepRoutNotices_);\n    sweepRoutNotices_.clear();\n"
DRAIN_END = "        runQueuedFlights();  // no handover on an AI half: the flights play now\n"
DRAIN_DISMISS = "    runQueuedFlights();  // the handover's dismissal plays the sweep's flights (#261)\n"

MUTANTS = {
    # #259: the flag at the end (4bf80f / 4bf88a after 4bf864) and its consumers
    "side-current-player": (R, [(HDR, SIDE, SIDE.replace("1 - model_.state.firstPlayer", "model_.state.currentSide"))]),
    "side-picked-in-hotseat": (R, [(HDR, SIDE, SIDE.replace("1 - model_.state.firstPlayer", "model_.playerSide"))]),
    "side-first-player": (R, [(HDR, SIDE, SIDE.replace("1 - model_.state.firstPlayer", "model_.state.firstPlayer"))]),
    "side-hotseat-vs-ai": (R, [(HDR, SIDE, SIDE.replace("hotseat() ?", "!hotseat() ?"))]),
    "grade-picked-side": (R, [(BATTLE, GRADE, GRADE.replace("endSide_", "model_.playerSide"))]),
    "nudge-picked-side": (R, [(BATTLE, EF, EF.replace("endSide_", "model_.playerSide"))]),
    "column-picked-side": (R, [(BATTLE, COLUMN, COLUMN.replace("endSide_", "model_.playerSide"))]),
    "settle-picked-side": (R, [(BATTLE, SETTLE, SETTLE.replace("endSide_", "model_.playerSide"))]),
    "report-picked-side": (R, [(BATTLE, INSIDE, "    in.side = model_.playerSide;\n")]),
    # #261: 4bfea1 before 00497f60 (4bfede)
    "flights-before-handover": (F, [(BATTLE, QUEUE, "    presentRoutFlights(sweepRoutFlights_);\n")]),
    "flights-after-notices": (F, [(BATTLE, QUEUE + "    sweepRoutFlights_.clear();\n" + NOTICES,
                                   NOTICES + QUEUE + "    sweepRoutFlights_.clear();\n")]),
    "flights-dropped": (F, [(BATTLE, QUEUE, "")]),
    "no-drain-at-sweep-end": (F, [(BATTLE, DRAIN_END, "")]),
    "no-drain-on-dismiss": (F, [(BATTLE, DRAIN_DISMISS, "")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s53_result.log"), "a")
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
