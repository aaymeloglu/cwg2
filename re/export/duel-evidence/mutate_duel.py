"""Mutation check for the counter-battery question 0x6b and 0048e740's duel block (#11). Each mutant must fail
a test under its filter.
Usage: mutate_duel.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own Ninja build/. Mutants run in parallel without touching tracked sources.
Results append to mutate_duel.log."""
import concurrent.futures, datetime, json, pathlib, re, shlex, subprocess, sys, tempfile
from pathlib import Path

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

COMBAT = "engine/src/rules/combat.cpp"
PRES = "engine/src/rules/presentation.cpp"
SCREEN = "engine/src/shell/screens/battle_screen.cpp"
ATTACK = "engine/src/shell/screens/battle_screen_attack.cpp"

F = "[duel11],[human11]"

AI = "    return (rng.roll(0, 32767) * 100 >> 15) <= 90;\n"
CAND_GATE = ("    if (!attackUsesRangedLadder(attacker, weapons) || !enemyHexHoldsGun(state, attacker, finalHexId, weapons))\n"
             "        return -1;\n    // 490d54")
SECOND = "    if (occupants.size() == 2) {\n"
TIE = "        if (range < second) {\n"
FORM = "    if (gun.formation != 1 && cls != 11 && cls != 12) return -1;      // 490de2..490e09\n"
RANGE = "    if (hexDistance(attacker.hexId, aimedHexId) > range) return -1;  // 490e0b, distance stored before scatter\n"
SPOT = "    if (!attacker.spotted) return -1;                                 // 490e1a\n"
SUPPLY = "    if (gun.supply <= 0) return -1;                                   // 490e24\n"
EXCH = "        opts.counterBattery && !withdraw && !shortRange &&\n"
RECHECK = ("        opts.counterBattery && !withdraw && !shortRange &&\n"
           "        counterBatteryCandidate(state, attackerIdx, opts.indirect ? opts.indirect->aimedHexId : result.defenderHexIdAtStart,\n"
           "                                result.defenderHexIdAtStart, t.unitTypes, t.weapons) >= 0;\n")
SLOT_RANGE = "        if (weaponIntCol(gun, t.weapons, \"Range\", 0) <= 1) continue;  // 48edbe..48edea\n"
SCALE = "        const FirePowerContext fire{.scaleDownFlag = gun.formation == 0,\n"
GUN_PUSH = "        result.counterBatteryShots.push_back({.gunIdx = gunIdx});      // clip 00403650(D, e70, 0) at 48ee06\n"
GUN_LEADER = "            if (shot.casualties.leaderReplaced) result.counterBatteryShots.back().attackerLeaderKilled = true;\n"
OUTCOME = "                                              static_cast<int>(predictions[i]));  // 48ee31..48ee77\n"
HALF = "            if (j < predictions.size() && predictions[j] != MoraleOutcome::kStandFast) power *= 0.5;\n"
STACK = "            power *= rangedTargetMultiplier(attackerSlots.size(), weaponIntCol(victim, t.weapons, \"Range\", 0),\n"
INDIRECT = "            if (indirect)  // 48ef3a"
LEADER = "                                             /*leaderArg=*/99999, /*leaderRearBonus=*/false,\n"
HOTLEAD = "            applyHotLeadStatDamage(state, victimIdx, TerrainDamageClass::kAttack, shot.severity,\n"
SHOT = "            // 00462700(A, D, amount, AO, 0, 0) and 00462a60"
LEADER_GATE = "    if (arrivalHexOrSentinel == 0 || arrivalHexOrSentinel == 99999) {\n"
PAY = "        payOneSupply(state.units[size_t(gunIdx)]);  // 48f110..48f11e\n"
DESTROY = "    if (state.units[size_t(attackerIdx)].men <= 0) result.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;\n}\n\n// The ranged and short"
CLIP_TYPE = "        tryAddClip(steps, video, variantRng, in.defenderSide, gun.unitType, VideoAction::kAttackerFires,\n"
CLIP_LEADER = "        if (gun.attackerLeaderKilled) {\n            tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kLeaderKilled,\n"
BRIDGE = "        input.counterFire.push_back({.unitType = videoUnitTypeOf(units[size_t(gun.gunIdx)], unitTypes_),\n"
BRIDGE_LEADER = "                                     .attackerLeaderKilled = gun.attackerLeaderKilled});\n"
ASK_WITHDRAWN = "    const int gun = opts.withdrawArtillery\n                        ? -1\n"
ASK_HUMAN = "        if (!state.aiControlled[size_t(state.units[size_t(gun)].side)])\n            return askArtilleryQuestion(ArtilleryQuestion::kCounterBattery"
ASK_AI = "        opts.counterBattery = aiCounterBattery(rng_);\n"
FIN = "    return askCounterBattery(unitIdx, toHexId, impact, opts);\n}\n"
ANSWER = "        pending.options.counterBattery = yes;\n"
AFTER_NO = "    return askCounterBattery(pending.unitIdx, pending.aimedHex, pending.impact, pending.options);\n"

MUTANTS = {
    # 477711..477733: the computer's answer
    "ai-yes-below-90": (F, [(COMBAT, AI, AI.replace("<= 90", "< 90"))]),
    "ai-inverted": (F, [(COMBAT, AI, AI.replace("<= 90", "> 90"))]),
    # 490d20..490e4d: the question's gates
    "candidate-no-hex-gate": (F, [(COMBAT, CAND_GATE, CAND_GATE.replace(" || !enemyHexHoldsGun(state, attacker, finalHexId, weapons)", ""))]),
    "candidate-short-attacker": (F, [(COMBAT, CAND_GATE, CAND_GATE.replace("!attackUsesRangedLadder(attacker, weapons) || ", ""))]),
    "candidate-first-only": (F, [(COMBAT, SECOND, "    if (false) {\n")]),
    "candidate-tie-takes-second": (F, [(COMBAT, TIE, TIE.replace("<", "<="))]),
    "formation-gate-dropped": (F, [(COMBAT, FORM, "")]),
    "formation-class-ignored": (F, [(COMBAT, FORM, FORM.replace(" && cls != 11 && cls != 12", ""))]),
    "range-from-final-hex": (F, [(COMBAT, RANGE, RANGE.replace("aimedHexId", "finalHexId"))]),
    "range-gate-dropped": (F, [(COMBAT, RANGE, "")]),
    "spotted-gate-dropped": (F, [(COMBAT, SPOT, "")]),
    "supply-gate-dropped": (F, [(COMBAT, SUPPLY, "")]),
    # resolveFireExchange: withdrawal suppresses the duel; the flag is rechecked
    "withdraw-not-suppressing": (F, [(COMBAT, EXCH, EXCH.replace(" !withdraw &&", ""))]),
    "flag-not-rechecked": (F, [(COMBAT, RECHECK, "        opts.counterBattery && !withdraw && !shortRange;\n")]),
    # 48eda6..48f131: the block
    "range1-slot-fires": (F, [(COMBAT, SLOT_RANGE, "")]),
    "scale-down-always": (F, [(COMBAT, SCALE, SCALE.replace("gun.formation == 0", "true"))]),
    "scale-down-never": (F, [(COMBAT, SCALE, SCALE.replace("gun.formation == 0", "false"))]),
    "outcome-scale-dropped": (F, [(COMBAT, OUTCOME, "                                              0);\n")]),
    "half-dropped": (F, [(COMBAT, HALF, "")]),
    "half-reads-DO-i": (F, [(COMBAT, HALF, HALF.replace("predictions[j]", "predictions[i]"))]),
    "leader-roll-needs-casualties": (F, [(COMBAT, LEADER_GATE, "    if ((arrivalHexOrSentinel == 0 || arrivalHexOrSentinel == 99999) && menKilled > 0) {\n")]),
    "stack-term-dropped": (F, [(COMBAT, STACK, STACK.replace("attackerSlots.size()", "0"))]),
    "indirect-term-dropped": (F, [(COMBAT, INDIRECT, "            if (false)  // 48ef3a")]),
    "leader-not-rolled": (F, [(COMBAT, LEADER, LEADER.replace("99999", "1"))]),
    "hotlead-dropped": (F, [(COMBAT, HOTLEAD, "            if (false) applyHotLeadStatDamage(state, victimIdx, TerrainDamageClass::kAttack, shot.severity,\n")]),
    "hotlead-needs-men": (F, [(COMBAT, HOTLEAD, "            if (victim.men > 0) applyHotLeadStatDamage(state, victimIdx, TerrainDamageClass::kAttack, shot.severity,\n")]),
    "dead-attacker-skipped": (F, [(COMBAT, SHOT, "            if (victim.men <= 0) continue;\n" + SHOT)]),
    "supply-not-paid": (F, [(COMBAT, PAY, "")]),
    "destroyed-not-flagged": (F, [(COMBAT, DESTROY, DESTROY.replace("    if (state.units[size_t(attackerIdx)].men <= 0) result.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;\n", ""))]),
    # Presentation: one counter-fire clip per gun from its own type (48ee06), its own leader clip (48f0d9; #459)
    "gun-not-recorded": (F, [(COMBAT, GUN_PUSH, "")]),
    "gun-leader-not-recorded": (F, [(COMBAT, GUN_LEADER, "")]),
    "clip-reads-primary-type": (F, [(PRES, CLIP_TYPE, CLIP_TYPE.replace("gun.unitType", "in.defenderUnitType"))]),
    "clip-leader-collapsed": (F, [(PRES, CLIP_LEADER, CLIP_LEADER.replace("gun.attackerLeaderKilled", "in.attackerLeaderKilled"))]),
    "bridge-reads-primary": (F, [(SCREEN, BRIDGE, BRIDGE.replace("gun.gunIdx", "result.defenderIdx"))]),
    "bridge-leader-dropped": (F, [(SCREEN, BRIDGE_LEADER, "                                     .attackerLeaderKilled = false});\n")]),
    # The shell: who answers 0x6b, and when
    "asked-after-withdrawal": (F, [(ATTACK, ASK_WITHDRAWN, "    const int gun = false\n                        ? -1\n")]),
    "human-defender-rolled": (F, [(ATTACK, ASK_HUMAN, ASK_HUMAN.replace("!state.aiControlled[size_t(state.units[size_t(gun)].side)]", "false"))]),
    "asks-the-attacker-seat": (F, [(ATTACK, ASK_HUMAN, ASK_HUMAN.replace("state.units[size_t(gun)].side", "state.currentSide"))]),
    "ai-always-yes": (F, [(ATTACK, ASK_AI, "        opts.counterBattery = true;\n")]),
    "ai-never-yes": (F, [(ATTACK, ASK_AI, "        opts.counterBattery = false;\n")]),
    "no-question-after-ai-0x6a": (F, [(ATTACK, FIN, "    return commitAttack(unitIdx, toHexId, opts);\n}\n")]),
    "answer-inverted": (F, [(ATTACK, ANSWER, "        pending.options.counterBattery = !yes;\n")]),
    "no-question-after-human-no": (F, [(ATTACK, AFTER_NO, "    return commitAttack(pending.unitIdx, pending.aimedHex, pending.options);\n")]),
    # Not a mutant: the shell's aimed hex (toHexId) differs from the impact only on a scattered indirect shot, which the rules test
    # "the range test reads the aimed hex" covers through counterBatteryCandidate.
}

names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
log = open(pathlib.Path(__file__).with_name("mutate_duel.log"), "a")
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
