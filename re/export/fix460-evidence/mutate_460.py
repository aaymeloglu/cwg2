"""Mutation check for #460: the move-time question's Yes replaces the wounded attached commander
(replaceMoveQuestionLeader). Each mutant must fail a test under its filter.
Usage: mutate_460.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_460.log."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

RULES = "engine/src/rules/leader_replacement.cpp"
INPUT = "engine/src/shell/screens/battle_screen_input.cpp"

F = "[fix460]"

BRANCH = "    if (!validOrg(state, attached) || attached == unit.orgIdx) return selectAndReplaceLeader(state, unitIdx, rng);\n"
FILL = "    fillOrgCommand(state, attached, rng, /*writeF18=*/false);\n"
LOOP = "    for (BattleUnit& u : state.rosterRecords())\n        if (u.orgIdx == attached) u.leaderIdx = commander;\n"
SITE = "    if (yes) replaceMoveQuestionLeader(model_.state, pending->unitIdx, rng_);\n"

MUTANTS = {
    # The original's 00462e60(-1, unit) for every Yes
    "attached-replaces-own-org": (F, [(RULES, BRANCH, "    return selectAndReplaceLeader(state, unitIdx, rng);\n")]),
    "site-calls-own-org": (F, [(INPUT, SITE, SITE.replace("replaceMoveQuestionLeader", "selectAndReplaceLeader"))]),
    # 004ad5b0's apply (f18 when empty) instead of 00463600's
    "f18-written": (F, [(RULES, FILL, FILL.replace("false", "true"))]),
    # The HQ unit
    "hq-follow-dropped": (F, [(RULES, LOOP, "")]),
    "hq-follow-placed-only": (F, [(RULES, LOOP, LOOP.replace("state.rosterRecords()", "state.units"))]),
    "follow-writes-carrier": (F, [(RULES, LOOP, LOOP.replace("u.orgIdx == attached", "u.orgIdx == attached || u.attachedOrgIdx == attached"))]),
    # Not a mutant: sending a carrier of its own org down the attached path. fillOrgCommand then the
    # follow loop write the same commander and unit leader as selectAndReplaceLeader (00463600 writes
    # the unit after the same tiers; deriveHomeOrgIds reads no unit). Run once as
    # "self-attached-org-path": survived, as expected.
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_460.log"), "a")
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
