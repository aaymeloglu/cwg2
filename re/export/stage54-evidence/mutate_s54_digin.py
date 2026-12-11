"""Mutation check for Stage 54 lane digin: the Dig In / Rest pre-checks and their silence (#272), the ladder's
supply gate and the order tiers (#281), and the Game Controls items and D key (#273). Each mutant must fail a
test under its filter.
Usage: mutate_s54_digin.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s54_digin.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

ORDERS = "engine/src/rules/orders.cpp"
INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
BATTLE_H = "engine/src/shell/screens/battle_screen.h"
DRIVER = "engine/src/shell/screens/ai_turn_driver.cpp"

F = "[stage54]"

MP = "    return unit.mp != 0 && unit.mp == unitFullMp(unit, unitTypes);\n"
DIG_ROUTED = '    if (isRouted(unit)) return {false, "Cannot dig in while routed"};\n'
DIG_DUG = '    if (unit.dugIn) return {false, "Already dug in"};\n'
REST_ROUTED = '    if (isRouted(unit)) return {false, "Cannot rest while routed"};\n'
REST_GATE = "    const OrderResult legal = checkRest(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx);\n    if (!legal.ok) return legal;\n    BattleUnit& unit = state.units[size_t(unitIdx)];\n\n    const WeaponSupplyInfo weapon"
DIG_APPLY_GATE = "    const OrderResult legal = checkDigIn(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx);\n    if (!legal.ok) return legal;\n    BattleUnit& unit = state.units[size_t(unitIdx)];\n\n    // 004bc690"
CHECK_DIG = "    return cwg2::checkDigIn(model_.state, *unitIdx, unitTypes_, model_.set.map, tileInfo_, terrFx_, transFx_);\n"
LADDER = "    return unit.supply < weapon.fullSupply + 2;"
WORKS = "    if (!engineerWorks && resupplyLadderAsked(unit, weaponSupplyInfo(unit, weapons_)))\n"
AI_TIER = "    OrderResult devIssueDigIn() { return input_.issueDigIn(SupplyTier::kFull); }\n"
DIG_TIER = "    applyResupplyToUnit(state, unitIdx, weapon, map, tier);\n\n    // Stat buff (Task 15): dig-in"
ENABLE = "                    menu_cmd::kDigIn, menu_cmd::kRestAndResupply, menu_cmd::kChangeFormation})\n"
D_KEY = "            case 'd': case 'D':\n                dispatchMenuCommand(ctx, menu_cmd::kDigIn);\n                return;\n"
MENU_GUARD = "            if (aiControlsCurrentSide() || anyModalOpen()) break;\n            pressButtonBar1("
REDIRECT = "    if (unit->dugIn) {  // 00475b00 case 4"
FLIPPED = "unit->formation == 1 ? 0 : 1, unitTypes_"
FLIP = "    if (otherFormationDigs && screen_.devIssueFormationToggle().ok) return;\n"
REST_TAIL = "    if (otherFormationDigs && screen_.devIssueFormationToggle().ok) return;\n    screen_.devIssueRest(ctx, SupplyTier::kFull);\n"
MOVE_TAIL = "    if (screen_.aiSelectUnit(unitIdx)) issueDigInOrder(ctx, unitIdx);\n}"
NO_TIER = "    if (requested == SupplyTier::kNo) return {requested, requested, current, 0};\n"
ZONE = "                            : command == menu_cmd::kRestAndResupply ? BattleHud::kRestButtonIndex\n"

MUTANTS = {
    # #272: each conjunct of 004bb9d0 / 004bb500, the appliers re-asking them, the Rest button's pre-check, silence
    "digin-routed-passes": (F, [(ORDERS, DIG_ROUTED, "")]),
    "digin-dug-in-passes": (F, [(ORDERS, DIG_DUG, "")]),
    "mp-over-passes": (F, [(ORDERS, MP, "    return unit.mp != 0 && unit.mp >= unitFullMp(unit, unitTypes);\n")]),
    "mp-short-passes": (F, [(ORDERS, MP, "    return unit.mp != 0 && unit.mp <= unitFullMp(unit, unitTypes);\n")]),
    "rest-routed-passes": (F, [(ORDERS, REST_ROUTED, "")]),
    "rest-refuses-dug-in": (F, [(ORDERS, REST_ROUTED, REST_ROUTED + '    if (unit.dugIn) return {false, ""};\n')]),
    "rest-apply-skips-gate": (F, [(ORDERS, REST_GATE, REST_GATE.replace("if (!legal.ok) return legal;", "(void)legal;"))]),
    "digin-apply-skips-gate": (F, [(ORDERS, DIG_APPLY_GATE, DIG_APPLY_GATE.replace("if (!legal.ok) return legal;", "(void)legal;"))]),
    "rest-button-no-precheck": (F, [(BATTLE, "        if (!input_.checkRest().ok) return;\n", "")]),
    "digin-refusal-hint": (F, [(INPUT, CHECK_DIG, "    const OrderResult r = cwg2::checkDigIn(model_.state, *unitIdx, unitTypes_, model_.set.map, tileInfo_, terrFx_, transFx_);\n    if (!r.ok) rejectHint(r.reason, \"\");\n    return r;\n")]),
    # #281: the ladder's supply gate, the tiers the orders carry
    "ladder-plus-one": (F, [(ORDERS, LADDER, "    return unit.supply < weapon.fullSupply + 1;")]),
    "ladder-at-or-below": (F, [(ORDERS, LADDER, "    return unit.supply <= weapon.fullSupply + 2;")]),
    "engineer-asks-ladder": (F, [(BATTLE, WORKS, "    if (resupplyLadderAsked(unit, weaponSupplyInfo(unit, weapons_)))\n")]),
    "ai-digin-tier-no": (F, [(BATTLE_H, AI_TIER, AI_TIER.replace("kFull", "kNo"))]),
    "digin-ignores-tier": (F, [(ORDERS, DIG_TIER, DIG_TIER.replace("map, tier)", "map, SupplyTier::kFull)"))]),
    # #273: the items enabled, routed to their zone, refused on the computer's half; the D key
    "menu-items-greyed": (F, [(BATTLE, ENABLE, "                    menu_cmd::kSkipUnit})\n")]),
    "no-d-key": (F, [(BATTLE, D_KEY, "")]),
    "menu-ai-half": (F, [(BATTLE, MENU_GUARD, MENU_GUARD.replace("aiControlsCurrentSide() || ", ""))]),
    "menu-rest-digs-in": (F, [(BATTLE, ZONE, ZONE.replace("kRestButtonIndex", "kDigInButtonIndex"))]),
    # to-file 2: a No request grants nothing (004bdc60 skips 0x414)
    "no-tier-reaches-grant": (F, [(ORDERS, NO_TIER, "")]),
    # ruling (b): the AI's action-4 chain (00475b00 case 4, 00476e60 case 4)
    "ai-no-dug-in-redirect": (F, [(DRIVER, REDIRECT, "    if (false) {  // 00475b00 case 4")]),
    "ai-flip-tests-own-formation": (F, [(DRIVER, FLIPPED, "unit->formation, unitTypes_")]),
    "ai-flip-ignores-terrain": (F, [(DRIVER, FLIP, FLIP.replace("otherFormationDigs && ", "(void)otherFormationDigs, "))]),
    "ai-no-flip": (F, [(DRIVER, FLIP, "")]),
    "ai-no-rest-fallback": (F, [(DRIVER, REST_TAIL, FLIP)]),
    "reject-hint-speaks-for-ai": (F, [(INPUT, "    if (model_.state.aiControlled[size_t(model_.state.currentSide)]) return;\n    hud_.setMapHint(", "    hud_.setMapHint(")]),
    "ai-move-tail-old-digin": (F, [(DRIVER, MOVE_TAIL, "    if (screen_.aiSelectUnit(unitIdx)) screen_.devIssueDigIn();\n}")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s54_digin.log"), "a")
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
