"""Mutation check for Stage 37: #103 (the panel's stat9 store at the selection, the AI's per-order selection,
a load's saved selection, the attack tail and the grind)
and #130 (the morale fill colour 0047a030 and its chain 00464d50 / 00464ca0). Each mutant must fail a [stage37] test.
Usage: mutate_s37.py <worktree root> [mutant-name ...]   (no names: every mutant)
CWG2_DATA must point at the game data, or a corpus case skips (the baseline refuses a skip).
Results append to mutate_s37.log.
Not a mutant: `<` to `<=` in chargeReadinessShort is equivalent. Both sums are integers (4 stat + an int leader
slot), and no integer n gives n * 0.2 * 0.02 == 1.2 - 0.3 or 1.4 - 0.3 in double, so the equality never occurs."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
INPUT = "engine/src/shell/screens/battle_screen_input.h"
COMBAT = "engine/src/rules/combat.cpp"
GRIND = "engine/src/shell/attack_grind.cpp"
HUD = "engine/src/shell/screens/battle_hud.cpp"
ELIG = "engine/src/rules/combat_eligibility.cpp"
ORDERS = "engine/src/rules/orders.cpp"
DRIVER = "engine/src/shell/screens/ai_turn_driver.cpp"
SCREEN = "engine/src/shell/screens/battle_screen.cpp"
PRESELECT = "selectsBeforeChecks(order.action) && screen_.aiSelectUnit(order.unitNum);"
ADJ_SELECT = "            if (!screen_.aiSelectUnit(order.unitNum)) return;  // 4773b1, before the target check\n"
RESELECT = "            if (pendingRestoredSelection_) selectUnit(*pendingRestoredSelection_);\n"

SEL = "        refreshUnitMorale(model_.state, unitIdx, ruleTables());\n"
TAIL = "which the port does not model.\n    if (attacker.men > 0) refreshUnitMorale(state, attackerIdx, tables);\n"
GRIND_STORE = "    refreshUnitMorale(model.state, *attackerIdx, tables);\n"
CLEARS = "    return attackNumberInPlace(state, unitIdx) > margin + base;"
READY = "    return threshold < attackNumberInPlace(state, unitIdx);"
GATE = "    if (chargeReadinessShort(chargeReadinessInPlace(state, unitIdx), threshold)) return false;\n"
THRESH = "    return (unitClass == 5 && formation == 0) ? 1.2 : 1.4;"
BRANCH = """    const bool strong = unitTypeCanCharge(state.units[size_t(unitIdx)], unitTypes)
                            ? chargeReadyInPlace(state, unitIdx, unitTypes)                // 47a06b
                            : attackNumberClears(state, unitIdx, 0.2, unitTypes, weapons);  // 47a076..47a081"""
BRANCH_INV = """    const bool strong = !unitTypeCanCharge(state.units[size_t(unitIdx)], unitTypes)
                            ? chargeReadyInPlace(state, unitIdx, unitTypes)                // 47a06b
                            : attackNumberClears(state, unitIdx, 0.2, unitTypes, weapons);  // 47a076..47a081"""
TIERS = "    return strong ? 2 : 1;"
LOW = "    if (!attackNumberClears(state, unitIdx, 0.0, unitTypes, weapons)) return 0;"

F = "[stage37]"
MUTANTS = {
    "no-selection-store": (F, [(INPUT, SEL, "")]),
    "no-tail-store": (F, [(COMBAT, TAIL, "which the port does not model.\n")]),
    "no-tail-guard": ("[stage37],[stage25]", [(COMBAT, TAIL, "which the port does not model.\n    refreshUnitMorale(state, attackerIdx, tables);\n")]),
    "no-grind-store": (F, [(GRIND, GRIND_STORE, "")]),
    "ai-attack-selects-late": (F, [(DRIVER, PRESELECT, "false;")]),
    "ai-moveadjacent-selects-late": (F, [(DRIVER, ADJ_SELECT, ""),
                                         (DRIVER, "dispatchMoveOrAttack(ctx, order, target, /*selected=*/true);",
                                          "dispatchMoveOrAttack(ctx, order, target);")]),
    "restore-no-reselect": (F, [(SCREEN, RESELECT, "")]),
    "tiers-swapped": (F, [(HUD, TIERS, "    return strong ? 1 : 2;")]),
    "low-is-mid": (F, [(HUD, LOW, LOW.replace("return 0;", "return 1;"))]),
    "charge-inverted": (F, [(HUD, BRANCH, BRANCH_INV)]),
    "clears-ge": (F, [(ELIG, CLEARS, CLEARS.replace(" > ", " >= "))]),
    "clears-no-margin": (F, [(ELIG, CLEARS, CLEARS.replace("margin + base", "base"))]),
    "ready-le": (F, [(ORDERS, READY, READY.replace(" < ", " <= "))]),
    "threshold-swapped": (F, [(ORDERS, THRESH, THRESH.replace("1.2 : 1.4", "1.4 : 1.2"))]),
    "no-readiness-gate": (F, [(ORDERS, GATE, "")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s37.log"), "a")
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
