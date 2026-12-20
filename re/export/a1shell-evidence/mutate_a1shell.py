"""Mutation check for #11 ruling B, Lane B (shell presentation of the second attacker slot A1): the per-slot
00498990 notices and string 29, the per-slot outcome clips, A1's combat-log BRK line, and the screen's 0x6b
answers reaching resolveAttack. Each mutant must fail a test under its filter.
Usage: mutate_a1shell.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_a1shell.log."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

BS = "engine/src/shell/screens/battle_screen.cpp"
PR = "engine/src/rules/presentation.cpp"
LOG = "engine/src/shell/combat_log.cpp"
F = "[a1shell]"

FLUSH = "        queueThrough(result.retreatMoves.size(), b.routFlightsEnd, b.routNoticesEnd);\n"
W29 = "        if (b.kind == CombatOutcomeKind::kRetreat) queueNotice(3, kAttackersWithdrewText);\n"
LOOP = "    for (const auto& b : result.attackerBreaks) {\n        queueThrough(result.retreatMoves.size(),"
TAIL = "    queueThrough(result.retreatMoves.size(), result.routFlights.size(), result.routNotices.size());\n}\n"
A0 = "            input.attackerOutcome = attackerSlotOutcome(b);\n"
A1 = "        } else if (b.unitIdx == result.secondAttackerIdx && b.unitIdx >= 0"
A1TYPE = "videoUnitTypeOf(a1, unitTypes_),"
RHEX = "            outcome.retreatHexTerrain = terrainAt(model_.set.map, b.retreatHexId);\n"
OWN = "        CombatOutcome outcome{clipKind(b.kind, b.fled), input.defenderHexTerrain};\n"
DESTROY = "    if (result.attackerOutcomeKind == CombatOutcomeKind::kSurrenderDestroy)\n        input.attackerOutcome ="
APPEND = ("    if (const auto& a1 = input.secondAttackerOutcome)\n"
          "        appendOutcome(steps, video, variantRng, a1->side, a1->unitType, a1->outcome);\n")
A0APPEND = "    appendOutcome(steps, video, variantRng, input.attackerSide, input.attackerUnitType, input.attackerOutcome);\n"
LEADER = ("        if (gun.attackerLeaderKilled) {\n"
          "            tryAddClip(steps, video, variantRng, in.attackerSide, in.attackerUnitType, VideoAction::kLeaderKilled,\n")
LOGLABEL = "        const std::string& label = slot.unitIdx == result.attackerIdx ? attackerLabel : secondAttackerLabel;\n"
SLOTA1 = "    add(result.secondAttackerIdx, result.secondAttackerOutcomeKind);\n"
SLOTSD = "        if (kind == CombatOutcomeKind::kSurrenderDestroy) {\n"
SLOTS = "engine/src/rules/combat.cpp"
BSA = "engine/src/shell/screens/battle_screen_attack.cpp"
HUMAN6B = "        order.options.counterBattery = yes;\n"
AI6B = "        opts.counterBattery = aiCounterBattery(rng_);\n"

MUTANTS = {
    # queueAttackRetreats: 00498990 per slot (48f42f..48f4cf), its notices then string 29 (498b21..498b53)
    "notices-flushed-before-29": (F, [(BS, FLUSH, "        queueThrough(result.retreatMoves.size(), result.routFlights.size(), result.routNotices.size());\n")]),
    "flights-flushed-at-first-slot": (F, [(BS, FLUSH, FLUSH.replace("b.routFlightsEnd", "result.routFlights.size()"))]),
    "29-for-A0-only": (F, [(BS, W29, W29.replace("if (b.kind == CombatOutcomeKind::kRetreat)",
                                                 "if (b.kind == CombatOutcomeKind::kRetreat && b.unitIdx == result.attackerIdx)"))]),
    "29-from-A0-kind-after-all": (F, [(BS, W29, ""), (BS, TAIL, TAIL.replace(
        "\n}\n", "\n    if (result.attackerOutcomeKind == CombatOutcomeKind::kRetreat) queueNotice(3, kAttackersWithdrewText);\n}\n"))]),
    "A1-slot-skipped": (F, [(BS, LOOP, LOOP.replace("{\n", "{\n        if (b.unitIdx != result.attackerIdx) continue;\n"))]),
    "A1-before-A0": (F, [(BS, "    for (const auto& b : result.attackerBreaks) {\n        queueThrough",
                          "    for (const auto& b : std::vector(result.attackerBreaks.rbegin(), result.attackerBreaks.rend())) {\n        queueThrough")]),
    # buildCombatPresentationInput: each slot's clip from its own entry (498b38, 497cdc)
    "A0-clip-from-presentation-kind": (F, [(BS, A0, "            { auto o = attackerSlotOutcome(b); o.kind = clipKind(result.attackerOutcomeKind, b.fled); input.attackerOutcome = o; }\n")]),
    "A1-clip-dropped": (F, [(BS, A1, A1.replace("b.unitIdx == result.secondAttackerIdx", "false"))]),
    "A1-clip-any-entry": (F, [(BS, A1, A1.replace("b.unitIdx == result.secondAttackerIdx && ", ""))]),
    "A1-clip-A0-type": (F, [(BS, A1TYPE, "input.attackerUnitType,")]),
    "retreat-clip-start-hex": (F, [(BS, RHEX, RHEX.replace("b.retreatHexId", "result.attackerHexIdAtStart"))]),
    "rout-clip-own-hex": (F, [(BS, OWN, OWN.replace("input.defenderHexTerrain", "input.attackerHexTerrain"))]),
    "rout-clip-ignores-flight-exit": (F, [(BS, OWN, OWN.replace("b.fled", "true"))]),
    "destroy-loses-to-break": (F, [(BS, DESTROY, DESTROY.replace("if (result.attackerOutcomeKind", "if (false && result.attackerOutcomeKind"))]),
    # buildCombatPresentation: A1's clip after A0's; leaderkilled keeps A0's type (48f0d9)
    "builder-A1-not-appended": (F, [(PR, APPEND, "")]),
    "builder-A1-before-A0": (F, [(PR, A0APPEND + APPEND, APPEND + A0APPEND)]),
    "builder-leaderkilled-A1-type": (F, [(PR, LEADER, LEADER.replace(
        "in.attackerUnitType", "in.secondAttackerOutcome ? in.secondAttackerOutcome->unitType : in.attackerUnitType"))]),
    # combat_log: A1's BRK line
    # combat_log BRK lines from attackerSlotOutcomes: A0's and A1's entries, or their destruction
    "log-A1-dropped": (F, [(SLOTS, SLOTA1, "")]),
    "log-A1-labelled-A0": (F, [(LOG, LOGLABEL, LOGLABEL.replace("? attackerLabel : secondAttackerLabel", "? attackerLabel : attackerLabel"))]),
    "log-destroy-ignored": (F, [(SLOTS, SLOTSD, SLOTSD.replace("if (kind", "if (false && kind"))]),
    # BattleScreenInput: the human's 0x6b Yes (490e4d) and the computer's roll (477711) reach resolveAttack
    "screen-human-6b-not-forwarded": (F, [(BSA, HUMAN6B, "        order.options.counterBattery = false;\n")]),
    "screen-ai-6b-not-forwarded": (F, [(BSA, AI6B, "        (void)aiCounterBattery(rng_);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_a1shell.log"), "a")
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
