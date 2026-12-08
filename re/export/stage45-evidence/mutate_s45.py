"""Mutation check for Stage 45: the unit queue, Select Next / Previous / Skip / Centre, done marking, the board
exit's next unit and Auto-Select Next Unit (#164, #165, #175). Each mutant must fail a test under its filter.
Usage: mutate_s45.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s45.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

CYCLE = "engine/src/shell/screens/unit_cycle.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
ATTACK = "engine/src/shell/screens/battle_screen_attack.cpp"
FLOW = "engine/src/rules/movement_flow.cpp"
PREFS = "engine/src/shell/prefs.cpp"
PREFS_H = "engine/src/shell/prefs.h"

F = "[stage45]"

MP_TEST = "                if (bu.mp <= 0 && *stateIdx != admit) continue;\n"
SAME = "    if (sameHalf && removed == removed_) return;\n"
HALF = "    const bool sameHalf = built_ && turn_ == state.turn && side_ == state.currentSide;\n"
ADMIT = "    const int admit = sameHalf && contains(orderedUnit) ? orderedUnit : -1;\n"
DIR = "    const int dir = step == Step::kNext ? 1 : -1;\n"
HEAD = "        at = dir > 0 ? n - 1 : 1 % n;  // one step short of the head\n"
DONE = "        if (!e.done) return e.unitIdx;\n"
NEXT_GATE = ("            if (anyModalOpen()) break;\n"
             "            cycleSelection(")
NEXT_AI = "    if (aiControlsCurrentSide()) return;\n    unitCycle_.sync(model_, unitTypes_);\n"
CENTRE_PICK = "    centerCameraOnHex(model_.state.units[size_t(*pick)].hexId);\n"
SKIP_GATE = "            if (aiControlsCurrentSide() || anyModalOpen()) break;\n            skipUnit(ctx);\n"
SKIP_FLAG = "    if (model_.selectedUnit) unitCycle_.setDone(*model_.selectedUnit, true);\n"
CENTRE_GATE = "            if (panelClicksRefused() || anyModalOpen() || !model_.selectedUnit) break;\n"
UNDO_SELECT = "                    selectUnit(*undone);\n"
UNDO_FLAG = "                    unitCycle_.setDone(*undone, false);\n"
UNDO_CENTRE = "                    centerCameraOnHex(model_.state.units[size_t(*undone)].hexId);\n"
EXIT_PICK = "        next = unitCycle_.pick(exiting, UnitCycle::Step::kNext);\n"
EXIT_SELF = "        if (next == exiting) next.reset();\n"
EXIT_SYNC = ("    unitCycle_.sync(model_, unitTypes_);\n"
             "    if (next) {\n")
EXIT_CENTRE = "        centerCameraOnHex(model_.state.units[size_t(*next)].hexId);\n"
KEYS_NEXT = "            case '=': case '+': case 'n': case 'N':\n"
KEYS_PREV = "            case '-': case 'p': case 'P':\n"
ENABLE = ("                    menu_cmd::kSelectNextUnit, menu_cmd::kSelectPreviousUnit, menu_cmd::kSkipUnit,\n"
          "                    menu_cmd::kCenterOnUnit})\n")
AI_FLAG = "    if (model_.state.aiControlled[size_t(model_.state.currentSide)]) return;\n    // A delete during this order has rebuilt the queue (0046c670, Q8) before the flag is set.\n"
TAIL_SYNC = "    unitCycle_.sync(model_, unitTypes_, unitIdx);\n"
TAIL_FLAG = "    unitCycle_.setDone(unitIdx, true);\n"
AUTO_ASK = "    if (autoSelectNextUnit()) pendingAutoSkip_ = unitIdx;\n"
MOVE_TAIL = "    if (!pendingBoardExit_) closeOrder(unitIdx);\n"
EXIT_NO_TAIL = "        closeOrder(pending.unitIdx);\n"
FORM_TAIL = "    closeOrder(unitIdx);  // 0044cee0's tail; the attack-time reform (prepareAttackFormation) has none\n"
DIG_TAIL = "    closeOrder(unitIdx);  // 0044cda0's tail\n"
ATTACK_TAIL = "        closeOrder(unitIdx);\n"
REST_TAIL = "            input_.closeOrder(unitIdx);  // 0044cbf0's tail\n"
RALLY_TAIL = "            input_.closeOrder(req->unitIdx);  // 0044c850 / 0044ca90's tail (and their 0044a630 at entry)\n"
SETTLE_WAIT = "    if (anyModalOpen() || !modalQueue_.empty() || moveAnim_ || input_.pendingBoardExit()) return;\n    input_.clearPendingAutoSkip();\n"
SETTLE_OTHER = "    if (model_.selectedUnit && *model_.selectedUnit != *unit) return;\n"
AFFORD = "    const auto affordable = [mp](int cost) { return cost > 0 && cost <= mp; };\n"
ATTACK_COST = '    if (affordable(ownHex(&TerrFxRow::attack, TerrainModContext{weaponIntCol(unit, weapons, "Range", 0)}))) return true;\n'
FORM_COST = "    if (affordable(ownHex(&TerrFxRow::form, {}))) return true;\n"
STEP = "            MoveAdmission::blocked)\n            return true;\n    }\n    return false;\n}\n\nbool closeUnitOrder("
ZERO = "    if (unitCanStillAct(state, unitIdx, tables)) return false;\n    state.units[size_t(unitIdx)].mp = 0;\n"
LOAD = '    p.autoSelectNextUnit = readBool(doc, "autoSelectNextUnit", false);'
DEFAULT = "    bool autoSelectNextUnit = false;\n"
UNDO_SKIP = "                input_.clearPendingAutoSkip();  // the undone order's Auto-Select Skip goes with it\n"
SETTLE_DONE = "    if (!unitCycle_.isDone(*unit)) return;\n"

MUTANTS = {
    # The queue (00449cb0): membership, the rebuild triggers, the kept slot
    "queue-mp-test-dropped": (F, [(CYCLE, MP_TEST, "")]),
    "queue-admit-ignored": (F, [(CYCLE, ADMIT, "    const int admit = -1;\n")]),
    "queue-admit-unqueued": (F, [(CYCLE, ADMIT, "    const int admit = sameHalf ? orderedUnit : -1;\n")]),
    "queue-no-rebuild-on-delete": (F, [(CYCLE, SAME, "    if (sameHalf) return;\n")]),
    "queue-no-rebuild-on-half": (F, [(CYCLE, HALF, "    const bool sameHalf = built_;\n")]),
    "queue-rebuild-every-sync": (F, [(CYCLE, SAME, "")]),
    # The pick (0044a3e0 / 0044a540) and deviation 27
    "pick-direction-swapped": (F, [(CYCLE, DIR, "    const int dir = step == Step::kNext ? -1 : 1;\n")]),
    "pick-done-not-skipped": (F, [(CYCLE, DONE, "        return e.unitIdx;\n")]),
    "pick-outside-queue-from-second": (F, [(CYCLE, HEAD, "        at = 0;\n")]),
    "pick-outside-queue-dead": (F, [(CYCLE, HEAD, "        return std::nullopt;\n")]),
    # Next / Previous (0x9c77 / 0x9c78): gates, camera, keys, menu, the half start's head
    "next-on-ai-half": (F, [(BATTLE, NEXT_AI, NEXT_AI.replace("aiControlsCurrentSide()", "false"))]),
    "next-in-computer-vs-computer": (F, [(BATTLE, NEXT_AI, NEXT_AI.replace("aiControlsCurrentSide()", "panelClicksRefused()"))]),
    "next-under-modal": (F, [(BATTLE, NEXT_GATE, NEXT_GATE.replace("if (anyModalOpen()) break;", ";"))]),
    "next-not-centred": (F, [(BATTLE, CENTRE_PICK, "")]),
    "next-keys-no-plus": (F, [(BATTLE, KEYS_NEXT, "            case '=': case 'n': case 'N':\n")]),
    "next-keys-no-N": (F, [(BATTLE, KEYS_NEXT, "            case '=': case '+': case 'n':\n")]),
    "previous-keys-no-p": (F, [(BATTLE, KEYS_PREV, "            case '-': case 'P':\n")]),
    "menu-items-greyed": (F, [(BATTLE, ENABLE, "                    })\n")]),
    # Skip (0x9c9e) and Centre (0x9c8c)
    "skip-on-ai-half": (F, [(BATTLE, SKIP_GATE, SKIP_GATE.replace("aiControlsCurrentSide() || ", ""))]),
    "skip-under-modal": (F, [(BATTLE, SKIP_GATE, SKIP_GATE.replace(" || anyModalOpen()", ""))]),
    "skip-flags-nothing": (F, [(BATTLE, SKIP_FLAG, "")]),
    "centre-on-ai-half": (F, [(BATTLE, CENTRE_GATE, CENTRE_GATE.replace("panelClicksRefused() || ", ""))]),
    # Undo (0x9cc3)
    "undo-no-reselect": (F, [(BATTLE, UNDO_SELECT, "                    input_.recomputeMoveRange();\n")]),
    "undo-keeps-done": (F, [(BATTLE, UNDO_FLAG, "")]),
    "undo-not-centred": (F, [(BATTLE, UNDO_CENTRE, "")]),
    # The order tails (0044a670 block): each site, the AI seat, the rebuild before the flag
    "tail-flags-on-ai-half": (F, [(INPUT, AI_FLAG, AI_FLAG.split("\n", 1)[1])]),
    "tail-rebuild-without-unit": (F, [(INPUT, TAIL_SYNC, "    unitCycle_.sync(model_, unitTypes_);\n")]),
    "tail-flag-dropped": (F, [(INPUT, TAIL_FLAG, "")]),
    # Not a mutant: closeOrder's shading recompute after the MP write. The move range is the same before
    # and after (a spent unit has no affordable step), and the attack range differs only where the target
    # hex's Attack cost fits the leftover MP and the unit's own hex's does not, which needs a second
    # terrain the screen fixture lacks. Run once as "tail-shading-stale": survived.
    "move-tail-dropped": (F, [(INPUT, MOVE_TAIL, "")]),
    "move-tail-under-exit-modal": (F, [(INPUT, MOVE_TAIL, "    closeOrder(unitIdx);\n")]),
    "exit-no-tail-dropped": (F, [(INPUT, EXIT_NO_TAIL, "")]),
    "formation-tail-dropped": (F, [(INPUT, FORM_TAIL, "")]),
    "digin-tail-dropped": (F, [(INPUT, DIG_TAIL, "")]),
    "attack-tail-dropped": (F, [(ATTACK, ATTACK_TAIL, "")]),
    "rest-tail-dropped": (F, [(BATTLE, REST_TAIL, "")]),
    "rally-tail-dropped": (F, [(BATTLE, RALLY_TAIL, "")]),
    # 0044a670 and the MP write
    "afford-zero-cost": (F, [(FLOW, AFFORD, AFFORD.replace("cost > 0 && ", ""))]),
    "afford-strictly-below-mp": (F, [(FLOW, AFFORD, AFFORD.replace("cost <= mp", "cost < mp"))]),
    "attack-cost-unread": (F, [(FLOW, ATTACK_COST, "")]),
    "attack-cost-no-weapon-range": (F, [(FLOW, ATTACK_COST, ATTACK_COST.replace(
        'TerrainModContext{weaponIntCol(unit, weapons, "Range", 0)}', "TerrainModContext{}"))]),
    "form-cost-unread": (F, [(FLOW, FORM_COST, "")]),
    "neighbour-step-unread": (F, [(FLOW, STEP, STEP.replace("            return true;\n    }", "            continue;\n    }"))]),
    "mp-not-zeroed": (F, [(FLOW, ZERO, ZERO.replace("    state.units[size_t(unitIdx)].mp = 0;\n", ""))]),
    "mp-zeroed-always": (F, [(FLOW, ZERO, "    state.units[size_t(unitIdx)].mp = 0;\n")]),
    # #175: the board exit's next unit
    "exit-picks-previous": (F, [(BATTLE, EXIT_PICK, EXIT_PICK.replace("kNext", "kPrevious"))]),
    "exit-selects-itself": (F, [(BATTLE, EXIT_SELF, "")]),
    "exit-no-rebuild": (F, [(BATTLE, EXIT_SYNC, "    if (next) {\n")]),
    "exit-not-centred": (F, [(BATTLE, EXIT_CENTRE, "")]),
    # #165: Auto-Select Next Unit
    "auto-ignores-option": (F, [(INPUT, AUTO_ASK, "    pendingAutoSkip_ = unitIdx;\n")]),
    "auto-never-asks": (F, [(INPUT, AUTO_ASK, "")]),
    "auto-under-walk": (F, [(BATTLE, SETTLE_WAIT, SETTLE_WAIT.replace(" || moveAnim_", ""))]),
    "auto-under-modal": (F, [(BATTLE, SETTLE_WAIT, SETTLE_WAIT.replace("anyModalOpen() || ", ""))]),
    "auto-repeats": (F, [(BATTLE, SETTLE_WAIT, SETTLE_WAIT.replace("    input_.clearPendingAutoSkip();\n", ""))]),
    "auto-overrides-new-selection": (F, [(BATTLE, SETTLE_OTHER, "")]),
    # Undo's clear and settleAutoSelect's done test each cover an undone order on their own (Undo also
    # clears the flag the done test reads), so removing one changes nothing; the pair is the gate.
    "auto-survives-undo": (F, [(BATTLE, UNDO_SKIP, ""), (BATTLE, SETTLE_DONE, "")]),
    "pref-file-default-on": (F, [(PREFS, LOAD, LOAD.replace("false", "true"))]),
    "pref-struct-default-on": (F, [(PREFS_H, DEFAULT, "    bool autoSelectNextUnit = true;\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s45.log"), "a")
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
