"""Mutation check for Stage 41 lane C: the battle-end unit pass 004ae1d0 and the brigade aggregate
004ae0a0 (writeBackUnits, aggregateBrigade), with #190's zeroing and #206's men pair.
Each mutant must fail a test under its filter.
Usage: mutate_s41c.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/ (lane C's branch). Results append to mutate_s41c.log. Run with
CWG2_DATA set: the McDl corpus case must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

WB = "engine/src/rules/campaign_writeback.cpp"
RUN = "engine/src/rules/campaign_run.cpp"

F = "[stage41]"
ORDER = ("    for (const BattleUnit& u : state.units)\n"
         "        if (state.removedFromRoster(u)) recordUnitInOrg(army, growthMen, named, u);\n"
         "    for (const BattleUnit& u : state.units)\n"
         "        if (!state.removedFromRoster(u)) recordUnitInOrg(army, growthMen, named, u);\n")
BRIGADE_PAIR = "        growthMen[b] = pair;\n"
MUTANTS = {
    # 004ae1d0's f14: the men a deleted slot had (#172)
    "f14-ignores-men-at-removal": (F, [(WB, "    const int men = u.menAtRemoval >= 0 ? u.menAtRemoval : u.men;\n",
                                        "    const int men = u.men;\n")]),
    # 004ae1d0's fought flag
    "f24-not-set": (F, [(WB, "    r.f24 = 1;\n", "")]),
    # DEVIATION (#190): the zeroing of an org no unit names
    "190-no-zeroing": (F, [(WB, "        if (!named[o]) army.orgs[o].f23 = 0;\n", "        (void)named[o];\n")]),
    # DEVIATION (#206): the pair sums every unit of an org, and a brigade's is its regiments' sum
    "pair-last-unit-only": (F, [(WB, "    growthMen[o].start += u.menAtStart;\n    growthMen[o].end += men;\n",
                                 "    growthMen[o].start = u.menAtStart;\n    growthMen[o].end = men;\n")]),
    "pair-brigade-kept": (F, [(WB, BRIGADE_PAIR, "")]),
    "pair-brigade-adds-own": (F, [(WB, BRIGADE_PAIR, "        growthMen[b].start += pair.start;\n        growthMen[b].end += pair.end;\n")]),
    # 004ae0a0's mean: 00475250 rounds half away from zero
    "mean-truncates": (F, [(WB, "roundHalfAway(double(f23) / n)", "f23 / n")]),
    # removed slots write before the end pass (0046c670's 004ae1d0, 46c6f3)
    "removed-not-first": (F, [(WB, ORDER, "    for (const BattleUnit& u : state.units) recordUnitInOrg(army, growthMen, named, u);\n")]),
    # 004adf70 calls 004ae0a0 at [0x4ec18c] == 3 only
    "aggregate-at-scale-2": (F, [(WB, "if (scenarioLevel == 3) aggregateBrigade", "if (scenarioLevel >= 2) aggregateBrigade")]),
    # closeEndedBattle runs the unit pass first
    "battle-end-skips-unit-pass": (F, [(RUN, "    ended.growthMen = writeBackUnits(run.army, ended.state, ended.inputs.scenarioLevel);",
                                        "    ended.growthMen.assign(run.army.orgs.size(), {});")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s41c.log"), "a")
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane C)")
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
