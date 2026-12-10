"""Mutation check for Stage 51 lane A: 00415680's coast ladder on ordinary moves (#258) and the retreat's
flee walk in 0045c1e0's retreat mode (#266). Each mutant must fail a test under its filter.
Usage: mutate_s51_rules.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s51_rules.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

COST = "engine/src/rules/movement_cost.cpp"
FLOW = "engine/src/rules/movement_flow.cpp"
RETREAT = "engine/src/rules/retreat.cpp"
STEPS = "engine/src/rules/attack_steps.cpp"

F = "[stage51]"

LADDER = ("    return toHex && hexsideAdmits(unit, unitTypes, map, fromHexId, toHexId) && rangeAdmits(range) &&\n"
          "           coastLadderAdmits(unitClassOf(unit, unitTypes), map, *toHex);\n")
MOVE_LEGAL = "    if (!stepAdmits(unit, unitTypes, map, fromHexId, toHexId, s)) return kBlockedMoveCost;\n"
FLAG = "        retreat ? seed : terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId, &TerrFxRow::move);\n"
ZOC = "    if (!retreat && isZocHex(state, unit.side, fromHexId, unitTypes, map) &&\n"
BUDGET = "retreat ? kRetreatBudget : -1"
DEBIT = ("            if (retreat) {\n"
         "                if (unit.mp == 1) unit.mp = 0;  // 45c665, ungated\n"
         "            } else {\n")
COLLAPSE = "                if (unit.mp == 1) unit.mp = 0;  // 45c665, ungated\n"
OWNER = "            takeStepHex(state, tables.map, to, unit.side, nullptr);\n"
WALK = ("        result.walked = walkFleePath(state, unitIdx, *hex, t, FleeAttackHexes{attackFromHex, targetHex},\n"
        "                                     FleeMode::kRetreat) != origin;\n")
VOICE = "    if (retreat.walked) result.retreatMoves.push_back(unitIdx);\n"

MUTANTS = {
    # #258: 00414e30's legality (414e99..414ed2)
    "ladder-dropped": (F, [(COST, LADDER, "    return toHex && hexsideAdmits(unit, unitTypes, map, fromHexId, toHexId) && rangeAdmits(range);\n")]),
    "movecost-legality-hexside-and-range-only": (F, [(COST, MOVE_LEGAL,
        "    if (!hexsideAdmits(unit, unitTypes, map, fromHexId, toHexId) || !rangeAdmits(s)) return kBlockedMoveCost;\n")]),
    "ladder-dropped-corpus-only": ("[stage51][corpus]", [(COST, LADDER, "    return toHex && hexsideAdmits(unit, unitTypes, map, fromHexId, toHexId) && rangeAdmits(range);\n")]),
    "hexside-dropped": (F, [(COST, LADDER, "    return toHex && rangeAdmits(range) &&\n"
                                           "           coastLadderAdmits(unitClassOf(unit, unitTypes), map, *toHex);\n")]),
    # #266: 0045c1e0's fifth argument
    "retreat-legality-on-move": (F, [(COST, FLAG, "        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId, &TerrFxRow::move);\n")]),
    "flight-legality-on-flee": (F, [(COST, FLAG, "        seed;\n")]),
    "retreat-zoc-on": (F, [(COST, ZOC, "    if (isZocHex(state, unit.side, fromHexId, unitTypes, map) &&\n")]),
    "retreat-budget-unittype-mp": (F, [(FLOW, BUDGET, "-1")]),
    "retreat-debits-like-flight": (F, [(FLOW, DEBIT, "            {\n")]),
    "retreat-no-collapse": (F, [(FLOW, COLLAPSE, "")]),
    "owner-write-dropped": (F, [(FLOW, OWNER, "")]),
    "retreat-straight-to-found": (F, [(RETREAT, WALK,
        "        state.stepUnit(unitIdx, *hex, t.unitTypes);\n        result.walked = true;\n        (void)origin;\n")]),
    "no-path-steps-anyway": (F, [(RETREAT, WALK, WALK.replace(" != origin;\n",
        " != origin;\n        if (unit.hexId != *hex) state.stepUnit(unitIdx, *hex, t.unitTypes);\n"))]),
    "attack-hexes-not-excluded": (F, [(RETREAT, WALK, WALK.replace("FleeAttackHexes{attackFromHex, targetHex}", "std::nullopt"))]),
    "voice-on-every-found-branch": (F, [(STEPS, VOICE, "    if (retreat.retreated) result.retreatMoves.push_back(unitIdx);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s51_rules.log"), "a")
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
