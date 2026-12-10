"""Mutation check for Stage 50 lane B: the strip buttons' press feedback (#255, 00485090) and the computer's
Charge icon (#254, 00476e60:477436). Each mutant must fail a test under its filter.
Usage: mutate_s50_hud.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s50_hud.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

BATTLE = "engine/src/shell/screens/battle_screen.cpp"
FLASH = "engine/src/shell/screens/button_press_flash.h"
HUD = "engine/src/shell/screens/battle_hud.cpp"
HUD_H = "engine/src/shell/screens/battle_hud.h"
ATTACK = "engine/src/shell/screens/battle_screen_attack.cpp"
INPUT_H = "engine/src/shell/screens/battle_screen_input.h"

PRESS = "[hud-255]"
CUTS = "corpus #255*"
CHARGE = "[charge-254]"
CHARGE_HUMAN = "#142*"

SOUND = "    if (index != BattleHud::kFormationButtonIndex) input_.playRow(kSoundFxButpressRow);  // 485108..48511b\n"
DONE_AT = "        if (elapsedMs_ < 2 * kFrameMs) return std::nullopt;\n"
SHOWING = "    bool pressedShowing() const { return active() && elapsedMs_ < kFrameMs; }\n"
REPLAY = "    for (const UiEvent& q : done->queued) handleEvent(ctx, q);\n"
DEFER = "    if (buttonPress_.active()) {\n        buttonPress_.defer(e);\n        return;\n    }\n"
FORM_GATE = "        if (!input_.checkFormationToggle().ok) return;\n"
DIG_GATE = "        if (!input_.checkDigIn().ok) return;\n"
UNDO_GATE = "        if (!aiTurn && !undo_.empty())\n"
TENT_GATE = "        if (!panelClicksRefused())\n            startButtonPress(BattleHud::kTentButtonIndex"
CLASS_TWO = "unitClassOf(unit, unitTypes_) == 2);"
CUT_X = "slotX + cut->dx, kButtonStripY,"
CUT_PICK = "*pressedButton_ == kDigInButtonIndex && pressedClassTwoDigIn_ ? kClassTwoDigInCut : listed;"
SLOT = "            const int slotX = cut->turnGroup == turnOnLeft ? kLeftSlotX : kRightSlotX;\n"
DECIDE = "    if (aiWantsCharge) hud_.showComputerCharge("
RELATCH = "        if (computerCharge) hud_.showComputerCharge(attackerSide, unitIdx, modeBefore);\n"
HUMAN = "    const bool computerCharge = charge == ChargeIntent::kAccepted && model_.state.aiControlled[size_t(attackerSide)];\n"
MODE = "        const UnitPanelMode mode = latched ? computer->mode : selectedUnitMode(model.state, idx, *unitTypes_);\n"
END_ANY = "        hud_.endComputerCharge();\n"

EFFECT = "    done->effect(ctx);\n"
ARMORY = "engine/src/shell/screens/armory_screen.cpp"
ARMORY_PRESSED = "    view_.pressedControl = flash_.pressedShowing() ? flash_.button() : -1;\n"
ARMORY_HOLD = "        flash_.defer(e);\n        return;\n"

MUTANTS = {
    # #255: 00485090's order and timing
    "sound-dropped": (PRESS, [(BATTLE, SOUND, "")]),
    "formation-sounds": (PRESS, [(BATTLE, SOUND, "    input_.playRow(kSoundFxButpressRow);\n")]),
    "action-at-60ms": (PRESS, [(FLASH, DONE_AT, "        if (elapsedMs_ < kFrameMs) return std::nullopt;\n")]),
    "pressed-cut-for-120ms": (PRESS, [(FLASH, SHOWING, "    bool pressedShowing() const { return active(); }\n")]),
    "input-not-held": (PRESS, [(BATTLE, DEFER, "")]),
    "held-input-dropped": (PRESS, [(BATTLE, REPLAY, "")]),
    "held-input-before-action": (PRESS, [(BATTLE, EFFECT, ""), (BATTLE, REPLAY, REPLAY + EFFECT)]),
    # The Armory's 004cf760 flash, now on ButtonPressFlash
    "armory-pressed-for-120ms": ("armory*", [(ARMORY, ARMORY_PRESSED, "    view_.pressedControl = flash_.active() ? flash_.button() : -1;\n")]),
    "armory-input-not-held": ("armory*", [(ARMORY, ARMORY_HOLD, "")]),
    # #255: the handlers' gates come before the feedback
    "formation-refusal-flashes": (PRESS, [(BATTLE, FORM_GATE, "")]),
    "digin-terrain-refusal-flashes": (PRESS, [(BATTLE, DIG_GATE, "        if (!input_.ownSideSelection()) return;\n")]),
    "empty-undo-flashes": (PRESS, [(BATTLE, UNDO_GATE, "        if (!aiTurn)\n")]),
    "ai-half-tent-flashes": (PRESS, [(BATTLE, TENT_GATE, "        if (true)\n            startButtonPress(BattleHud::kTentButtonIndex")]),
    # #255: the cut (00453f70's table, placed at the normal cut's strip offset)
    "class-two-never": (PRESS, [(BATTLE, CLASS_TWO, "false);")]),
    "cut-offset-dropped": (CUTS, [(HUD, CUT_X, "slotX, kButtonStripY,")]),
    "class-two-cut-ignored": (CUTS, [(HUD, CUT_PICK, "listed;")]),
    "cut-slot-unmirrored": (CUTS, [(HUD, SLOT, "            const int slotX = cut->turnGroup ? kRightSlotX : kLeftSlotX;\n")]),
    # #254: the computer's Charge lights the icon
    "no-light-at-decision": (CHARGE, [(ATTACK, DECIDE, "    if (false) hud_.showComputerCharge(")]),
    "not-held-past-resolve": (CHARGE, [(ATTACK, RELATCH, "")]),
    "human-charge-held": (CHARGE_HUMAN, [(ATTACK, HUMAN, "    const bool computerCharge = charge == ChargeIntent::kAccepted;\n")]),
    "live-mode-drawn": (CHARGE, [(HUD, MODE, "        const UnitPanelMode mode = selectedUnitMode(model.state, idx, *unitTypes_);\n")]),
    # The port's choice, not the original's: the other side's selection ends it too (endComputerCharge).
    "other-side-selection-keeps": (CHARGE, [(INPUT_H, END_ANY, "")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s50_hud.log"), "a")
def say(line):
    print(line, flush=True); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), filt]
def baseline(filt):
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
