"""Mutation check for #11 ruling B: A1, the attacker's stack mate as the second attacker slot (#470).
Each mutant must fail a test under its filter.
Usage: mutate_a1.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own Ninja build/. Mutants run in parallel without touching tracked sources.
Results append to mutate_a1.log."""
import concurrent.futures, datetime, json, pathlib, re, shlex, subprocess, sys, tempfile
from pathlib import Path

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

COMBAT = "engine/src/rules/combat.cpp"
STEPS = "engine/src/rules/attack_steps.cpp"
F = "[a1],[duel11]"

SEED = "        if (occupants.size() == 2) in.secondAttackerIdx = occupants[0] == attackerIdx ? occupants[1] : occupants[0];\n"
SEED_GATE = "    if (counterBattery) {\n        const std::vector<int>& occupants"
REFRESH = "    if (in.secondAttackerIdx >= 0) refreshUnitMorale(state, in.secondAttackerIdx, tables);\n"
CARRY = "            amount = roundHalfAway(power);  // 48efd6..48efde\n"
SHOT = "            const ShotResult shot = fireShot(in, gunIdx, victimIdx, amount,\n"
COUNT = "            power *= rangedTargetMultiplier(attackerSlots.size(),"
HALF = "            if (j < predictions.size() && predictions[j] != MoraleOutcome::kStandFast) power *= 0.5;\n"
SPLIT = "            if (j == 1) in.secondAttackerCasualties += slotCasualties;\n"
CHECK = "        if (!slotStands[j] || !standingOpponent) continue;\n"
RESOLVE = "            if (!slotStands[j] || slot == 0) {\n"
STRIP = "                broken.attacker = false;\n"
RATIO = "            attackerCasualtyRatios.push_back(\n"
WEIGHT = "            attackerOutcomes.push_back({mateMen, result.secondAttackerOutcomeKind});\n"
SUM = "    if (in.secondAttackerIdx >= 0) sums.attacker += term(in.secondAttackerIdx);\n"
LOOP = "    for (size_t j = 0; j < slotUnits.size(); ++j) {\n        if (!slotStands[j] || !standingOpponent) continue;\n"
SEV = "SeverityInputs{.victimSlotOutcome = attackerSlotOutcomes[j]}"
DEAD = "        (j == 0 ? result.attackerOutcomeKind : result.secondAttackerOutcomeKind) = CombatOutcomeKind::kSurrenderDestroy;\n"
TRAP = "    if (in.secondAttackerIdx >= 0) result.attackerTrappedStrength += trappedStrength(in.secondAttackerIdx);\n"

MUTANTS = {
    # 49601e..4960b8: the stack mate on this attack's own Yes only (DEVIATION #470)
    "a1-never-seeded": (F, [(COMBAT, SEED, "")]),
    "a1-seeded-without-yes": (F, [(COMBAT, SEED_GATE, SEED_GATE.replace("(counterBattery)", "(true)"))]),
    "a1-not-refreshed": (F, [(COMBAT, REFRESH, "")]),  # 49620f / 496224
    # 48efde: A1 starts from A0's rounded amount
    "amount-not-carried": (F, [(COMBAT, CARRY, "            const int shotAmount = roundHalfAway(power);\n"),
                               (COMBAT, SHOT, SHOT.replace("amount,", "shotAmount,"))]),
    "slot-count-ignored": (F, [(COMBAT, COUNT, COUNT.replace("attackerSlots.size()", "size_t(1)"))]),  # 48eeeb
    "two-defender-halving-dropped": (F, [(COMBAT, HALF, HALF.replace("j < predictions.size()", "j == 0"))]),  # R1
    "a1-check-skipped": (F, [(COMBAT, CHECK, CHECK.replace("!standingOpponent", "!standingOpponent || j == 1"))]),
    "a1-resolution-skipped": (F, [(COMBAT, RESOLVE, RESOLVE.replace("slot == 0", "slot == 0 || j == 1"))]),
    "strip-on-a0-alone": (F, [(COMBAT, STRIP, "                if (j == 0) broken.attacker = false;\n")]),
    "a1-casualties-not-split": (F, [(COMBAT, SPLIT, "")]),  # 0x519e5c
    "a1-ratio-missing": (F, [(COMBAT, RATIO, "            if (false) attackerCasualtyRatios.push_back(\n")]),
    "a1-weight-missing": (F, [(COMBAT, WEIGHT, "")]),
    "a1-report-sum-missing": (F, [(STEPS, SUM, "")]),  # 48f914
    "a1-check-before-a0": (F, [(COMBAT, LOOP, LOOP.replace("for (size_t j = 0; j < slotUnits.size(); ++j) {",
                                                           "for (size_t jj = slotUnits.size(); jj-- > 0;) { const size_t j = jj;"))]),  # 48f25b
    "a1-severity-uses-a0-slot": (F, [(COMBAT, SEV, SEV.replace("[j]", "[0]"))]),  # 48efee
    "a1-trapped-strength-missing": (F, [(COMBAT, TRAP, "")]),  # 48f93e
    "a1-destroyed-unsignalled": (F, [(COMBAT, DEAD, "        if (j == 0) result.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;\n")]),  # 48f02a
}

names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
log = open(pathlib.Path(__file__).with_name("mutate_a1.log"), "a")
def say(line):
    print(line, flush=True); log.write(line + "\n"); log.flush()

# fog-evidence/mutate.py's out-of-tree method: compile the mutated source beside the build and link it ahead of
# the library copy, so tracked sources are never edited and mutants run in parallel.
BUILD = root / "build"
subprocess.run(["cmake", "--build", str(BUILD), "--target", "cwg2_tests"], check=True, capture_output=True)
COMMANDS = json.loads((BUILD / "compile_commands.json").read_text())
LINK = shlex.split(subprocess.check_output(
    ["ninja", "-t", "commands", "cwg2_tests"], cwd=BUILD, text=True).splitlines()[-1].split(" && ")[1])

def baseline(filt):
    """The clean tree must pass with a non-empty match and no skip, or every 'killed' is vacuous."""
    exe = [str(BUILD / "cwg2_tests"), filt]
    ls = subprocess.run(exe + ["--list-tests"], capture_output=True, text=True, errors="replace").stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(exe, capture_output=True, text=True, errors="replace")
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r}"
    say(f"baseline {filt}: {n} test cases pass")

def run(name):
    filt, edits = MUTANTS[name]
    (file, _, _), = {(f, None, None) for f, _, _ in edits}
    entry, = (e for e in COMMANDS if Path(e["file"]).resolve() == (root / file).resolve())
    text = Path(entry["file"]).read_text()
    for _, old, new in edits:
        assert text.count(old) == 1, (name, old)
        text = text.replace(old, new)
    with tempfile.TemporaryDirectory(dir=BUILD) as directory:
        src = Path(directory) / Path(file).name
        src.write_text(text)
        obj = str(src.with_suffix(".o"))
        args = shlex.split(entry["command"])
        args[args.index("-o") + 1] = obj
        args[args.index(entry["file"])] = str(src)
        if subprocess.run(args, cwd=BUILD, capture_output=True).returncode != 0:
            return name, "BUILD FAIL"
        exe = str(src.with_suffix(".test"))
        link = LINK.copy()
        link[link.index("-o") + 1] = exe
        link.insert(link.index("-o"), obj)
        if subprocess.run(link, cwd=BUILD, capture_output=True).returncode != 0:
            return name, "LINK FAIL"
        t = subprocess.run([exe, filt], cwd=BUILD, capture_output=True, text=True, errors="replace")
        failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
        return name, (("killed by " + ", ".join(Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED")

head = subprocess.run(["git", "-C", str(root), "rev-parse", "--short", "HEAD"], capture_output=True,
                      text=True).stdout.strip()
say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head}: {' '.join(only) or 'every mutant'}")
for filt in dict.fromkeys(MUTANTS[n][0] for n in names): baseline(filt)
results = {}
with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
    for name, outcome in pool.map(run, names):
        results[name] = outcome
        say(f"{name}: {outcome}")
killed = sum(v.startswith("killed") for v in results.values())
say(f"{killed}/{len(results)} killed")
sys.exit(0 if killed == len(results) else 1)
