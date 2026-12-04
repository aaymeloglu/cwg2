"""Mutation check for Stage 41 lane A: the battle side (the combat counter's seed and tail step, men at removal).
Each mutant must fail a test under its filter.
Usage: mutate_s41a.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s41a.log. Run with CWG2_DATA set: the oracle
replay cases are [corpus] and must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

STATE = "engine/src/rules/battle_state.cpp"
DEF = "engine/src/rules/defenses_this_turn.cpp"
COMBAT = "engine/src/rules/combat.cpp"
EXIT = "engine/src/rules/board_exit.cpp"
MELEE = "engine/src/rules/melee_resolution.cpp"

F = "[stage41],[exchange2],[decision],[oracle-replay]"
CAP = "        counter = std::min(counter + add, kCombatCounterCap);\n"
L18 = "        return defenderIdx == rangedOpponentIdx ? 1 : 0;  // 0048e740: L18 only\n"
A0 = "    step(attackerIdx, dispatch != CombatDispatch::kRangedMutual ? 2 : friendlyFire ? 0 : 1);\n"
CALL = ("    stepCombatCounters(state, attackerIdx, tailDefenders, result.dispatch, broken ? broken->attackerOpponentIdx : -1,\n"
        "                       result.friendlyFire);\n")
MUTANTS = {
    # A1, the seed
    "seed-dropped": (F, [(STATE, "    bu.combatCounter = rawIntAt(u.raw, kCombatCounterField, 0);\n", "")]),
    "men-at-start-dropped": (F, [(STATE, "    bu.menAtStart = bu.men;", "    bu.menAtStart = 0;")]),
    # A2, the cap: none, or only on a raised slot (48f5ce / 48f67e cap a slot that was not raised)
    "no-cap": (F, [(DEF, CAP, "        counter = counter + add;\n")]),
    "cap-only-when-raised": (F, [(DEF, CAP, "        if (add > 0) counter = std::min(counter + add, kCombatCounterCap);\n")]),
    # A2, 0048e740's L18 gate (48f5b3): every defender raised, or L18 never surfaced
    "l18-gate-off": (F, [(DEF, L18, "        return 1;\n")]),
    "l18-not-surfaced": (F, [(COMBAT, CALL, CALL.replace("broken ? broken->attackerOpponentIdx : -1", "-1"))]),
    # A2, friendly fire ([0x4f9ef8], 48f663): ignored in the step, or not passed
    "friendly-fire-ignored": (F, [(DEF, A0, A0.replace("friendlyFire ? 0 : 1", "1"))]),
    "friendly-fire-not-passed": (F, [(COMBAT, CALL, CALL.replace("result.friendlyFire)", "false)"))]),
    # A2, 0048c510's exchange-2 skip (48dd0a): the step walks every defender
    "exchange-2-skip-off": (F, [(COMBAT, CALL, CALL.replace("tailDefenders,", "defenders,"))]),
    # A2, 0048dee0's +1 per defender (48e5f3)
    "short-defender-plus-2": (F, [(DEF, "        if (dispatch == CombatDispatch::kShortNoReturn) return 1;\n",
                                   "        if (dispatch == CombatDispatch::kShortNoReturn) return 2;\n")]),
    # A3, men at removal
    "exit-store-dropped": (F, [(EXIT, "    unit.menAtRemoval = unit.men;\n", "")]),
    "attacker-5-store-dropped": (F, [(MELEE, "        attacker.menAtRemoval = attacker.men;\n", "")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s41a.log"), "a")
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane A)")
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
