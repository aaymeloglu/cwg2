"""Mutation check for #405: the disabled frame drops mouse input on the HUD strip during every computer half,
except on the owned Overview popup. Each mutant must fail a test under its filter.
Usage: mutate_405.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_405.log. Pattern: stage45-evidence/mutate_s45.py."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

BATTLE = "engine/src/shell/screens/battle_screen.cpp"
HUD = "engine/src/shell/screens/battle_hud.h"

F = "[hud405],[battle_screen],[menu249]"

GATE = "    if (aiControlsCurrentSide() &&\n        (e.type == UiEvent::MouseDown || e.type == UiEvent::MouseUp || e.type == UiEvent::MouseMove) &&\n"
STRIP = "        return !minimapDragging_ && !minimapRect().contains(x, y) && bottomBarRect().contains(x, y);\n"

MUTANTS = {
    "gate-dropped": (F, [(BATTLE, GATE, GATE.replace("aiControlsCurrentSide() &&", "false &&"))]),
    "gate-every-half": (F, [(BATTLE, GATE, GATE.replace("aiControlsCurrentSide() &&", "true &&"))]),
    "gate-no-hover": (F, [(BATTLE, GATE, GATE.replace(" || e.type == UiEvent::MouseMove", ""))]),
    "gate-no-click": (F, [(BATTLE, GATE, GATE.replace("e.type == UiEvent::MouseDown || ", ""))]),
    "strip-covers-overview": (F, [(HUD, STRIP, STRIP.replace(" && !minimapRect().contains(x, y)", ""))]),
    "strip-catches-overview-drag": (F, [(HUD, STRIP, STRIP.replace("!minimapDragging_ && ", ""))]),
    # Not a mutant: widening the strip to the whole screen also drops the map's own mouse input on a
    # computer half, which today only reaches the right-click inspection. The original blocks that too (the
    # map 0x67 is a child of the disabled frame), so a test keeping it would pin an unported difference
    # (reported as a #405 follow-up). Run once as "strip-everywhere": survived.
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown

log = open(pathlib.Path(__file__).with_name("mutate_405.log"), "a")
def say(line):
    print(line, flush=True); log.write(line + "\n"); log.flush()
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
def tests(build, filt):
    return [str(build / "cwg2_tests"), filt]

def baseline(filt):
    """The clean tree must pass with a non-empty match and no skip, or every 'killed' is vacuous."""
    ls = subprocess.run(tests(root / "build", filt) + ["--list-tests"], capture_output=True, text=True,
                        errors="replace").stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(tests(root / "build", filt), capture_output=True, text=True, errors="replace")
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    say(f"baseline {filt}: {n} test cases pass")

build_cmd = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}

def run_mutant(name):
    """Mutates the tree in place, builds incrementally, runs the filter, restores the sources."""
    filt, edits = MUTANTS[name]
    texts = dict(originals)
    for f, old, new in edits:
        assert texts[f].count(old) == 1, (name, f, old)
        texts[f] = texts[f].replace(old, new)
    for f, _, _ in edits: (root / f).write_text(texts[f])
    b = subprocess.run(build_cmd, capture_output=True)
    for f, _, _ in edits: (root / f).write_text(originals[f])
    if b.returncode != 0: return "BUILD FAIL"
    t = subprocess.run(tests(root / "build", filt), capture_output=True, text=True, errors="replace")
    failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
    return ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"

head = git("rev-parse", "--short", "HEAD").stdout.strip()
say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head}: {' '.join(only) or 'every mutant'}")
subprocess.run(build_cmd, check=True, capture_output=True)
for filt in dict.fromkeys(MUTANTS[n][0] for n in names): baseline(filt)
results = {}
try:
    for name in names:
        results[name] = run_mutant(name)
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build_cmd, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
