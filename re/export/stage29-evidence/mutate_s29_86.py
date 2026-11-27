"""Mutation check for Stage 29's #86: the attacker slot seeded from +0xac in the ranged (0048e740) and short
(0048dee0) exchanges. Each mutant must fail a test in its own filter.
Usage: mutate_s29_86.py <worktree root> [mutant-name ...]   (no names: every mutant)
CWG2_DATA must point at the game data, or the corpus cases skip. Results append to mutate_s29_86.log."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
COMBAT = "engine/src/rules/combat.cpp"
RETREAT = "engine/src/rules/retreat.cpp"
STEPS = "engine/src/rules/attack_steps.h"

SEED = "    int attackerSlot = state.units[size_t(attackerIdx)].outcomeCode;\n"
SHORT_SCALE = "&result.defenderCasualties, shortRange ? attackerSlot : 0);"
SKIP = "    const bool routCheckRuns = !shortRange || attackerSlot == 0;\n"
KEEP2 = "    if (slotBefore == 2) return MoraleOutcome::kRout;  // 48f30e: 00463f20 skipped\n"
BLOCK = "    if (result.dispatch == CombatDispatch::kRangedMutual && attackerStands && attackerSlot != 0) {\n"
AGG = ": result.dispatch == CombatDispatch::kShortNoReturn ? meleeSlotOutcomeKind(broken->attackerSlot)"
ONE = "    if (slotOutcome == 1) return roundHalfAway(amount * 0.25);\n"
TWO = "    if (slotOutcome == 2) return roundHalfAway(amount * (1.0 / 6.0));\n"

F = "[stage29]"
MUTANTS = {
    "seed-zero": (F, [(COMBAT, SEED, "    int attackerSlot = 0;\n")]),
    "no-short-scale": (F, [(COMBAT, SHORT_SCALE, "&result.defenderCasualties, 0);")]),
    "scale-ranged-too": (F, [(COMBAT, SHORT_SCALE, "&result.defenderCasualties, attackerSlot);")]),
    "swap-constants": (F, [(STEPS, ONE, ONE.replace("0.25", "(1.0 / 6.0)")),
                           (STEPS, TWO, TWO.replace("(1.0 / 6.0)", "0.25"))]),
    "scale-truncates": (F, [(STEPS, TWO, "    if (slotOutcome == 2) return int(amount * (1.0 / 6.0));\n")]),
    "no-48e387-skip": (F, [(COMBAT, SKIP, "    const bool routCheckRuns = true;\n")]),
    "skip-in-ranged-too": (F, [(COMBAT, SKIP, "    const bool routCheckRuns = attackerSlot == 0;\n")]),
    "no-48f30e": (F, [(RETREAT, KEEP2, "")]),
    "block-only-after-check": (F, [(COMBAT, BLOCK, BLOCK.replace("attackerSlot != 0", "attackerSlot != 0 && attackerOpponentIdx >= 0"))]),
    "aggregate-ignores-seed": (F, [(COMBAT, AGG, ": result.dispatch == CombatDispatch::kShortNoReturn ? result.attackerOutcomeKind")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s29_86.log"), "a")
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
