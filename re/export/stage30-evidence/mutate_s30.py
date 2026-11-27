"""Mutation check for Stage 30: #119 (resolveExecDir's order) and #118 (ai_CalcMenRatio 0043b250's sums,
the 1000.0 arm, pending reinforcements counted, no outcome gate, own/other order). Each mutant must fail a [stage30] test.
Usage: mutate_s30.py <worktree root> [mutant-name ...]   (no names: every mutant)
CWG2_DATA must point at the game data, and gamefiles/WIN95 must exist, or a corpus case skips (the baseline
refuses a skip). Results append to mutate_s30.log."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
PATHS = "engine/src/gamedata/gamedata_paths.h"
PLANNER = "engine/src/rules/ai_planner.cpp"

FLAG = "        if (std::strcmp(argv[i], \"--exec-dir\") == 0) return argv[i + 1];\n"
ENV = "    if (envValue && *envValue) return envValue;\n"
DEFAULT = "    return root;\n}\n"
PENDING = "    for (const auto* units : {&state.units, &state.pendingReinforcements})\n"
PRE = "sumB += u.men;\n        }\n"
RESULT = PRE + "    return sumB == 0 ? 1000.0 : double(sumA) / double(sumB);\n"
CALL = "    const double men = menRatio(state, side, other);\n"

F = "[stage30]"
MUTANTS = {
    "env-before-flag": (F, [(PATHS, FLAG + "    if (envValue && *envValue) return envValue;\n", FLAG),
                            (PATHS, "    for (int i = 1; i + 1 < argc; ++i)\n",
                             "    if (envValue && *envValue) return envValue;\n    for (int i = 1; i + 1 < argc; ++i)\n")]),
    "no-flag": (F, [(PATHS, FLAG, "")]),
    "no-env": (F, [(PATHS, ENV, "")]),
    "default-empty": (F, [(PATHS, DEFAULT, "    return {};\n}\n")]),
    "plus-one": (F, [(PLANNER, RESULT, PRE + "    return (double(sumA) + 1.0) / (double(sumB) + 1.0);\n")]),
    "no-1000-arm": (F, [(PLANNER, RESULT, PRE + "    return double(sumA) / double(sumB == 0 ? 1 : sumB);\n")]),
    "1000-on-sumA": (F, [(PLANNER, RESULT, PRE + "    return sumA == 0 ? 1000.0 : double(sumA) / double(sumB);\n")]),
    "1000-constant": (F, [(PLANNER, RESULT, PRE + "    return sumB == 0 ? 999.0 : double(sumA) / double(sumB);\n")]),
    "no-pending": (F, [(PLANNER, PENDING, "    for (const auto* units : {&state.units})\n")]),
    "pending-only": (F, [(PLANNER, PENDING, "    for (const auto* units : {&state.pendingReinforcements})\n")]),
    "outcome-gate": (F, [(PLANNER, "        for (const BattleUnit& u : *units) {\n            if (u.side == a)",
                          "        for (const BattleUnit& u : *units) {\n            if (u.outcomeCode != kOutcomeActive) continue;\n            if (u.side == a)")]),
    "other-over-own": (F, [(PLANNER, CALL, "    const double men = menRatio(state, other, side);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s30.log"), "a")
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
