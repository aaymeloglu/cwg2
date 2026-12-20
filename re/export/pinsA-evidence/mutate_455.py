"""Mutation check for #455: the friendly-hex click's 0045cd40 gate and its 0045bd70 feedback.
Each mutant must fail a test under [issue455]. Pattern: re/export/stage45-evidence/mutate_s45.py.
Usage: mutate_455.py <tree> [mutant-name ...]   (no names: every mutant). Results append to mutate_455.log."""
import datetime, os, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
F = "[issue455]"
GATE = ("            if (hexId != model_.state.units[size_t(selIdx)].hexId &&\n"
        "                admitsAt(model_.state, selIdx, col, row, ruleTables(), /*fleeFlag=*/false))\n"
        "                issueMoveOrder(hexId);\n")

def gate(cond, call="issueMoveOrder(hexId)"):
    return f"            if ({cond})\n                {call};\n"

SELF = "hexId != model_.state.units[size_t(selIdx)].hexId"
ADMITS = "admitsAt(model_.state, selIdx, col, row, ruleTables(), /*fleeFlag=*/false)"
MUTANTS = {
    # 0045cd40 dropped: every friendly hex reaches 0045bd70, so a refused pair plays No sir.
    "pair-gate-dropped": (F, [(INPUT, GATE, gate(SELF))]),
    # 00415680 read on Flee (flag 1) instead of Move: the deployed battery's Unlimbered Flee admits.
    "flag-1-instead-of-0": (F, [(INPUT, GATE, gate(f"{SELF} && {ADMITS.replace('false', 'true')}"))]),
    # The pre-#455 port: only an in-range hex is ordered, so an unreachable one is inert.
    "inert-out-of-range": (F, [(INPUT, GATE, gate(f"{SELF} && {ADMITS} && moveRangePtr() && "
                                                 "moveRangePtr()->count(hexId)"))]),
    # 0045bd70 called with the feedback flag cleared, as for kind 0's deployed indirect unit.
    "feedback-flag-cleared": (F, [(INPUT, GATE, gate(f"{SELF} && {ADMITS}",
                                                    "issueMoveOrder(hexId, /*silentRejection=*/true)"))]),
    # No order at all.
    "never-ordered": (F, [(INPUT, GATE, "")]),
}
names = only or list(MUTANTS)
originals = {f: (root / f).read_text() for n in names for f, _, _ in MUTANTS[n][1]}
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]

def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_455.log"), "a")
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
            failed = sorted(set(re.findall(r"^(/\S+\.cpp):(\d+): FAILED", t.stdout, re.M)))
            results[name] = ("killed at " + ", ".join(f"{pathlib.Path(f).name}:{l}" for f, l in failed)
                             if t.returncode != 0 else "SURVIVED")
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
