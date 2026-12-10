"""Mutation check for Stage 49 lane B: the occupant insert 0045d430 (#234) and its three live callers.
Each mutant must fail a test under its filter.
Usage: mutate_s49_occupants.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s49_occupants.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

STATE = "engine/src/rules/battle_state.cpp"
FLOW = "engine/src/rules/movement_flow.cpp"
RETREAT = "engine/src/rules/retreat.cpp"

F = "[occupants]"

SWAP = "    if (unitClassOf(units[size_t(unitIdx)], unitTypes) == 2) std::swap(it->second.front(), it->second.back());\n"
SAME = "    if (units[size_t(unitIdx)].hexId == toHexId) return;\n    moveUnit(unitIdx, toHexId);\n"
MOVE = "    state.stepUnit(unitIdx, preview.destinationHexId, unitTypes);  // 0045cdd0's place (0045d430)\n"
FLEE = "            state.stepUnit(unitIdx, to, tables.unitTypes);  // 0045cdd0 (45c6e6 / 45c884)\n"
RETR = "        state.stepUnit(unitIdx, *hex, t.unitTypes);  // 0044d710 -> 0045c1e0 -> 0045cdd0\n"

MUTANTS = {
    # 0045d430 itself
    "swap-dropped": (F, [(STATE, SWAP, "")]),
    "class-test-infantry": (F, [(STATE, SWAP, SWAP.replace("== 2", "== 1"))]),
    "class-test-any": (F, [(STATE, SWAP, SWAP.replace("unitClassOf(units[size_t(unitIdx)], unitTypes) == 2", "true"))]),
    "front-insert-not-swap": (F, [(STATE, SWAP,
        "    if (unitClassOf(units[size_t(unitIdx)], unitTypes) == 2) std::rotate(it->second.begin(), "
        "it->second.end() - 1, it->second.end());\n")]),
    "same-hex-guard-dropped": (F, [(STATE, SAME, "    moveUnit(unitIdx, toHexId);\n")]),
    # The three live 0045cdd0 paths
    "move-appends": (F, [(FLOW, MOVE, "    state.moveUnit(unitIdx, preview.destinationHexId);\n")]),
    "flee-appends": (F, [(FLOW, FLEE, "            state.moveUnit(unitIdx, to);\n")]),
    "retreat-appends": (F, [(RETREAT, RETR, "        state.moveUnit(unitIdx, *hex);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s49_occupants.log"), "a")
def say(line):
    print(line, flush=True); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), filt]
def baseline(filt):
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
