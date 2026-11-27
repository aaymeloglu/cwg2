"""Mutation check for Stage 28's gates: #54 (leader health rescale), #104 (the move's and the retreat's
stat9 tail store, the approach's ladder value) and #105 (the Charge credit before CR 1 setup).
Each mutant must fail a test in its own filter.
Usage: mutate_s28.py <worktree root> [mutant-name ...]   (no names: every mutant)
CWG2_DATA must point at the game data, or the corpus cases skip. Results append to mutate_s28.log."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
COMBAT = "engine/src/rules/combat.cpp"
MOVE = "engine/src/rules/movement_flow.cpp"
RETREAT = "engine/src/rules/retreat.cpp"
ATTACK_UI = "engine/src/shell/screens/battle_screen_attack.cpp"

# #54
RESCALE_FN = "    return stat * (100 + (health - 99) / 2) / 100;\n"
RESCALE_CALL = "        raw = leaderHealthRescale(raw, leader.health);\n"
RAW_DECL = "    int raw = 0;\n"
CLAMP_RET = "    return double(std::clamp(raw, 1, 99));\n"
# #104
MOVE_TAIL = "    refreshUnitMorale(state, unitIdx, tables);\n\n    if (undo) undo->push(std::move(entry));\n"
MOVE_TAIL_GONE = "\n    if (undo) undo->push(std::move(entry));\n"
SNAPSHOT = "    UndoEntry entry;\n"
AFTER_SNAPSHOT = "    entry.vpHexValueBefore = state.vpHexValue;\n"
RETREAT_MOVE = "        state.moveUnit(unitIdx, *hex);  // 0044d710 -> 0045c1e0\n"
RETREAT_STORE = "        refreshUnitMorale(state, unitIdx, t);\n        // 0045c1e0 writes the owner byte"
RETREAT_STORE_GONE = "        // 0045c1e0 writes the owner byte"
LADDER_RESTORE = "        model_.state.units[size_t(plan.attackerIdx)].stat9 = stat9AtLadder;\n"
# #105
CREDIT = ("    if (opts.charge && isMeleeDispatch(result.dispatch)) {\n"
          "        result.charged = true;\n"
          "        BattleUnit& pricingUnit = state.units[0];\n"
          "        result.chargeCost = chargeCost;\n"
          "        state.moralePool[size_t(state.units[size_t(attackerIdx)].side)] -= chargeCost;\n"
          "        pricingUnit.historyStat += opts.chargeRolls;\n"
          "    }\n")
SETUP = "    refreshUnitMorale(state, attackerIdx, tables);\n    // The Firepower row's \"before\" sums"
BEFORE_SAMPLE = "    const FirepowerRowSums firepowerBefore = reportFirepowerSums(in, defenders);\n"
OLD_SITE = "    // CR 0x18 (the history-stat change, 004685c0(unit, 9) = -3"

F54 = "[leader-health]"
F104 = "[move-stat9],[retreat-search],[oracle-replay],[stage13]"
F105 = "[charge-credit-order],[exchange2],resolveAttack: *"
# name -> (filter, [(file, old, new), ...]); every old must occur exactly once.
MUTANTS = {
    "54-no-rescale": (F54, [(COMBAT, RESCALE_CALL, "")]),
    "54-no-halving": (F54, [(COMBAT, RESCALE_FN, "    return stat * (100 + (health - 99)) / 100;\n")]),
    "54-pivot-100": (F54, [(COMBAT, RESCALE_FN, "    return stat * (100 + (health - 100) / 2) / 100;\n")]),
    "54-floor-halving": (F54, [(COMBAT, RESCALE_FN, "    return stat * (100 + ((health - 99) >> 1)) / 100;\n")]),
    "54-rescale-after-clamp": (F54, [(COMBAT, RAW_DECL, RAW_DECL + "    int healthAtCopy = 99;\n"),
                                     (COMBAT, RESCALE_CALL, "        healthAtCopy = leader.health;\n"),
                                     (COMBAT, CLAMP_RET,
                                      "    return double(leaderHealthRescale(std::clamp(raw, 1, 99), healthAtCopy));\n")]),
    "104-move-no-store": (F104, [(MOVE, MOVE_TAIL, MOVE_TAIL_GONE)]),
    "104-move-store-at-origin-before-snapshot": (F104, [(MOVE, MOVE_TAIL, MOVE_TAIL_GONE),
                                                        (MOVE, SNAPSHOT, "    refreshUnitMorale(state, unitIdx, tables);\n" + SNAPSHOT)]),
    "104-move-store-at-origin-after-snapshot": (F104, [(MOVE, MOVE_TAIL, MOVE_TAIL_GONE),
                                                       (MOVE, AFTER_SNAPSHOT, AFTER_SNAPSHOT + "    refreshUnitMorale(state, unitIdx, tables);\n")]),
    "104-retreat-no-store": (F104, [(RETREAT, RETREAT_STORE, RETREAT_STORE_GONE)]),
    "104-retreat-store-before-move": (F104, [(RETREAT, RETREAT_STORE, RETREAT_STORE_GONE),
                                             (RETREAT, RETREAT_MOVE, "        refreshUnitMorale(state, unitIdx, t);\n" + RETREAT_MOVE)]),
    # Every test case ("*"), since the approach is exercised through the shell.
    "104-approach-keeps-move-stat9": ("*", [(ATTACK_UI, LADDER_RESTORE, "")]),
    "104-approach-no-store-on-refusal": (F104, [(ATTACK_UI,
        "    if (!result.ok && stat9AfterMove) model_.state.units[size_t(plan.attackerIdx)].stat9 = *stat9AfterMove;\n", "")]),
    "105-credit-at-old-site": (F105, [(COMBAT, CREDIT, ""), (COMBAT, OLD_SITE, CREDIT + OLD_SITE)]),
    "105-credit-after-setup-refresh": (F105, [(COMBAT, CREDIT, ""),
                                              (COMBAT, SETUP, "    refreshUnitMorale(state, attackerIdx, tables);\n" + CREDIT +
                                               "    // The Firepower row's \"before\" sums")]),
    "105-credit-after-before-sample": (F105, [(COMBAT, CREDIT, ""), (COMBAT, BEFORE_SAMPLE, BEFORE_SAMPLE + CREDIT)]),
    "105-credit-to-attacker": (F105, [(COMBAT, "        BattleUnit& pricingUnit = state.units[0];\n",
                                       "        BattleUnit& pricingUnit = state.units[size_t(attackerIdx)];\n")]),
    "105-no-credit": (F105, [(COMBAT, "        pricingUnit.historyStat += opts.chargeRolls;\n", "")]),
    # The credit is unclamped (44d383 is a plain add); clamping it here shows only in exchange 2's CR 0x18.
    "105-credit-clamped": (F105, [(COMBAT, "        pricingUnit.historyStat += opts.chargeRolls;\n",
                                   "        pricingUnit.historyStat = std::clamp(pricingUnit.historyStat + opts.chargeRolls, -20, 15);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s28.log"), "a")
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
