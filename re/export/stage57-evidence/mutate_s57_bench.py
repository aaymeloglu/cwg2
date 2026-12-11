"""Mutation check for Stage 57 lane bench: the reload releases a benched leader's stale f18 claim (DEVIATION #201,
rules/campaign_army.cpp releaseBenchedF18, called between mergeLeaders and fillVacancies). Each mutant must fail
a test under its filter.
Usage: mutate_s57_bench.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s57_bench.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

ARMY = "engine/src/rules/campaign_army.cpp"
F = "[stage57]"
CALL = "    releaseBenchedF18(army);  // DEVIATION (#201): not in 004aa7d0; frees benched leaders for the fill\n"
FILL = "    fillVacancies(army, tables, rng);\n"

MUTANTS = {
    # the gate's conjuncts
    "commander-not-named": (F, [(ARMY, "        named.insert(o.leaderId);\n", "")]),
    "pool-not-named": (F, [(ARMY, "        named.insert(o.leaderPool.begin(), o.leaderPool.end());\n", "")]),
    "wounded-released": (F, [(ARMY, "if (!leaderAvailable(army.leaders[it->second])) continue;",
        "if (army.leaders[it->second].health <= 0) continue;")]),
    "dead-released": (F, [(ARMY, "if (!leaderAvailable(army.leaders[it->second])) continue;",
        "if (army.leaders[it->second].outOfAction) continue;")]),
    "unresolved-released": (F, [(ARMY, "if (it == byId.end()) continue;", "if (it == byId.end()) { o.u18 = o.leaderId; continue; }")]),
    # the new f18
    "always-99999": (F, [(ARMY, "        o.u18 = o.leaderId;", "        o.u18 = kNoneId;")]),
    "vacant-skipped": (F, [(ARMY, "        o.u18 = o.leaderId;", "        if (o.leaderId != kNoneId) o.u18 = o.leaderId;")]),
    # the call site
    "no-call": (F, [(ARMY, CALL, "")]),
    "call-after-fill": (F, [(ARMY, CALL + FILL, FILL + CALL)]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s57_bench.log"), "a")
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
