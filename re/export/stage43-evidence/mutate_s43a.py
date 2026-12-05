"""Mutation check for Stage 43 lane A: captured supply, 00494750's supply arm (#210).
Each mutant must fail a test under its filter.
Usage: mutate_s43a.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a scratch worktree with its own build/. Results append to mutate_s43a.log. Run with CWG2_DATA set: the
a5 replay is a corpus case and must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

COMBAT = "engine/src/rules/combat.cpp"
RETREAT = "engine/src/rules/retreat.cpp"
MELEE = "engine/src/rules/melee_resolution.cpp"
STEPS = "engine/src/rules/attack_steps.cpp"

# The supply cases (stage43), the money and half-start cases (stage42), the a2-a5 dump replay (oracle-replay),
# the found branch and relocation (stage15), and the combat harness cases, which run combat_invariants (harness*).
F = "[stage43],[stage42],[oracle-replay],[stage15],harness*"
FORMULA = "    const int captured = w.supplyCost * victim.men * count / w.fullSupply;  // imul, imul, cdq, idiv\n"
SC = "    state.losses.supplyCaptured[capturerOf(victim)] += captured;  // 4947a8\n"
POOL = "    state.supplyPool[capturerOf(victim)] += captured;             // 4947af\n"
FOUND = "    const int captured = sameSide ? 0 : captureSupply(state, unitIdx, taken, t.weapons);\n"
TRAPPED = "    result.supplyCaptured = captureSupply(state, unitIdx, unit.supply, t.weapons);\n"
ZERO = "    unit.men = 0;\n"
DEF_ROUT = "        if (slotOutcome == 2) out.morale.supplyCaptured += surrenderRoutedSupply(state, unitIdx, t);\n"
ATT_ROUT = "        out.supplyCaptured = surrenderRoutedSupply(state, attackerIdx, t);  // 00497760(A, 1) at 498bbd\n"
WITHDRAW = "        out.supplyCaptured = captureSupply(state, attackerIdx, taken, t.weapons);\n"
MUTANTS = {
    # the formula (4947a2): the men at the call, multiply first, a truncating divide
    "men-before-casualties": (F, [(COMBAT, FORMULA, FORMULA.replace("victim.men", "victim.origMen"))]),
    "rounding": (F, [(COMBAT, FORMULA, FORMULA.replace("count / w.fullSupply",
                                                       "count + w.fullSupply / 2) / w.fullSupply").replace(
                                                           "w.supplyCost *", "(w.supplyCost *"))]),
    # 49476a: the victim's enemy
    "capturer-is-victim": (F, [(COMBAT, SC, SC.replace("capturerOf(victim)", "size_t(victim.side)")),
                               (COMBAT, POOL, POOL.replace("capturerOf(victim)", "size_t(victim.side)"))]),
    # 4947a8 / 4947af
    "supply-captured-store-dropped": (F, [(COMBAT, SC, "")]),
    "pool-store-dropped": (F, [(COMBAT, POOL, "")]),
    # the count read before the store (498ee2 / 498b83), not the supply left after it
    "found-count-after-store": (F, [(RETREAT, FOUND, FOUND.replace("taken,", "unit.supply,"))]),
    "withdraw-count-after-store": (F, [(RETREAT, WITHDRAW, WITHDRAW.replace("taken,", "attacker.supply,"))]),
    # the sites
    "found-site-dropped": (F, [(RETREAT, FOUND, "    const int captured = 0;\n")]),                      # 498f0d
    # 498efd: [0x4f9ef8] (AttackResult::friendlyFire) gates 498f0d
    "friendly-fire-gate-dropped": (F, [(RETREAT, FOUND, FOUND.replace("sameSide ? 0 : ", ""))]),
    "friendly-fire-gates-standin": (F, [(RETREAT, DEF_ROUT, DEF_ROUT.replace("slotOutcome == 2)", "slotOutcome == 2 && !sameSide)"))]),
    "friendly-fire-not-threaded": (F, [(STEPS, "/*sameSide=*/result.friendlyFire", "/*sameSide=*/false")]),
    "wrapper-trapped-site-dropped": (F, [(RETREAT, TRAPPED, "    if (!wrapperRolls)\n" + TRAPPED)]),       # 498dc8
    "halfstart-trapped-site-dropped": (F, [(RETREAT, TRAPPED, "    if (wrapperRolls)\n" + TRAPPED)]),      # 497c21
    "withdraw-site-dropped": (F, [(RETREAT, WITHDRAW, "")]),                                              # 498bac
    # 498dc8 / 497c21 read the men before the removal's zero
    "trapped-men-after-zero": (F, [(RETREAT, TRAPPED + "    unit.men = 0;\n", ZERO + TRAPPED)]),
    # the rout stand-ins (ruling 1, 497dad)
    "defender-rout-standin-dropped": (F, [(RETREAT, DEF_ROUT, "")]),
    "attacker-rout-standin-dropped": (F, [(RETREAT, ATT_ROUT, "")]),
    # the column (4947c5 / 4947cd): counter 0 for a defender victim, 1 for the attacker
    "column-melee-defender": (F, [(MELEE, "result.supplyCaptured[0] += r.morale", "result.supplyCaptured[1] += r.morale")]),
    "column-melee-attacker": (F, [(MELEE, "result.supplyCaptured[1] += moved", "result.supplyCaptured[0] += moved")]),
    "column-ranged-defender": (F, [(STEPS, "result.supplyCaptured[0] += morale", "result.supplyCaptured[1] += morale")]),
    "column-ranged-attacker": (F, [(COMBAT, "result.supplyCaptured[1] += morale", "result.supplyCaptured[0] += morale")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s43a.log"), "a")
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
            failed = sorted(set(re.findall(r"^(/\S+\.(?:cpp|h)):\d+: FAILED", t.stdout, re.M)))
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
