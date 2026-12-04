"""Mutation check for Stage 41 lane B: the save keys (B1) and the leader box's pips (B2).
Each mutant must fail a test under its filter.
Usage: mutate_s41b.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s41b.log. Run with CWG2_DATA set:
the corpus cases under the filter must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

SAVE = "engine/src/shell/save_file.cpp"
HUD = "engine/src/shell/screens/battle_hud.cpp"

F = "[stage41],[save],[battle_hud]"
MUTANTS = {
    # B1: each key the writer drops, and the parser's menAtStart fallback
    "drop-combatcounter-key": (F, [(SAVE, '        << "combatcounter=" << u.combatCounter << "\\n"\n', "")]),
    "drop-menatremoval-key": (F, [(SAVE, '        << "menatremoval=" << u.menAtRemoval << "\\n"\n', "")]),
    "drop-menatstart-key": (F, [(SAVE, '        << "menatstart=" << u.menAtStart << "\\n";\n', "        ;\n")]),
    "menatstart-default-not-men": (F, [(SAVE, 'readInt(sec, "menatstart", u.men)', 'readInt(sec, "menatstart", u.menAtStart)')]),
    # B2: the pip jump (49bfb1 jle), the big/small split, the small step, the back-up, the unit's counter
    "pip-jump-at-20": (F, [(HUD, "if (combatCounter > 20) return {4, 0};", "if (combatCounter >= 20) return {4, 0};")]),
    "pip-jump-gone": (F, [(HUD, "if (combatCounter > 20) return {4, 0};", "")]),
    "pip-split-swapped": (F, [(HUD, "return {n / 5, n % 5};", "return {n % 5, n / 5};")]),
    "pip-small-step-8": (F, [(HUD, "kLeaderPipSmallStep = 7;", "kLeaderPipSmallStep = 8;")]),
    "pip-no-back-up": (F, [(HUD, "kLeaderPipBackUp = 2,", "kLeaderPipBackUp = 0,")]),
    "pip-counter-only-with-leader": (F, [(HUD, "    box.combatCounter = unit.combatCounter;\n", ""),
                                         (HUD, "    box.leaderIdx = idx;\n", "    box.leaderIdx = idx;\n    box.combatCounter = unit.combatCounter;\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s41b.log"), "a")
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
        for f in {f for f, _, _ in edits}: (root / f).write_text(texts[f])
        b = subprocess.run(build, capture_output=True)
        for f in {f for f, _, _ in edits}: (root / f).write_text(originals[f])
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
