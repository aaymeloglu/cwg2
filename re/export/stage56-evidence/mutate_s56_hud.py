"""Mutation check for Stage 56 lane hud: ButtonBar1's per-unit icons and Undo's disabled cut (#274), and
Formation's routed refusal (#306), the resupply ladder's OK flash (#280). Each mutant must fail a test under its filter.
Usage: mutate_s56_hud.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s56_hud.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

ORDERS = "engine/src/rules/orders.cpp"
INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
HUD = "engine/src/shell/screens/battle_hud.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
MODAL = "engine/src/shell/resupply_modal.cpp"

T = "[stage56]"

APPLIER_GATE = "    const BattleUnit& unit = state.units[size_t(unitIdx)];\n\n    // Capability gate:"
ISSUE_PRE = "    if (const OrderResult pre = checkFormationToggle(unitIdx); !pre.ok) return pre;\n"

ROUTED = ("    if (unitIdx >= 0 && size_t(unitIdx) < state.units.size() && isRouted(state.units[size_t(unitIdx)]))\n"
          "        return {false, \"Cannot change formation while routed\"};\n")
DIG = "    art.digIn = checkDigIn(unitIdx).ok;\n"
REST = "    art.rest = checkRest(unitIdx).ok;\n"
FORM = "    art.formation = checkFormationToggle(unitIdx).ok;\n"
CLASS2 = "    art.classTwoDigIn = unitClassOf(model_.state.units[size_t(*unitIdx)], unitTypes_) == 2;  // 4bb3c3\n"
WOOD = "        const int woodSide = currentSide_ == 1 ? 1 : 0;\n"
WOODBLIT = "        drawWood(kBb1WoodSrc[woodSide], kBb1WindowDx);\n"
BB2WOOD = "        drawWood(kBb2WoodSrc[woodSide], kBb2WindowDx);\n"
TENT = "        drawCut(kTentCut);\n"
KEY = "    const std::optional<int> unitIdx = resolvePanelUnit(model_.state.currentSide);\n"
DIGCUT = "            drawCut((art.classTwoDigIn ? kClassTwoDigInCuts : kDigInCuts)[art.digIn ? 1 : 0]);\n"
RESTCUT = "            drawCut(kRestCuts[art.rest ? 1 : 0]);\n"
FORMCUT = "            drawCut(kFormationCuts[art.formation ? 1 : 0]);\n"
UNDO = "    if (mouse01Loaded_ && !undoEnabled_) drawCut(kUndoDisabledCut);\n"
PUSH = "        hud_.setButtonBar1Art(input_.buttonBar1Art());  // read at paint time, as the mode icon (#274)\n"

MUTANTS = {
    # #306: 0045db30's routed refusal
    "formation-no-routed-refusal": (T, [(ORDERS, ROUTED, "")]),
    # #306: the applier 0045dc00 has no routed test (the attack's reform 416e31..416e7c, 'F' at 44cf29)
    "applier-refuses-routed": (T, [(ORDERS, APPLIER_GATE, APPLIER_GATE.replace(
        "\n\n    // Capability gate:", "\n    if (isRouted(unit)) return {false, \"routed\"};\n\n    // Capability gate:"))]),
    "issue-formation-skips-precheck": (T, [(INPUT, ISSUE_PRE, "")]),
    # #274: the art follows the pre-checks (0x503's twins 004bb8b0 / 004bb690 / 0045db30, class 2 at 4bb3c3)
    "art-digin-always-on": (T, [(INPUT, DIG, "    art.digIn = true;\n")]),
    "art-rest-always-on": (T, [(INPUT, REST, "    art.rest = true;\n")]),
    "art-formation-always-on": (T, [(INPUT, FORM, "    art.formation = true;\n")]),
    "art-never-class-two": (T, [(INPUT, CLASS2, "    art.classTwoDigIn = false;\n")]),
    "art-always-class-two": (T, [(INPUT, CLASS2, "    art.classTwoDigIn = true;\n")]),
    "art-not-pushed": (T, [(BATTLE, PUSH, "")]),
    # #274: the paint (the window's wood 4bb30a..4bb32a, the cut picks 4bb3d0..4bb4a1, 004c4bb0's Undo)
    "wood-other-side": (T, [(HUD, WOOD, WOOD.replace("? 1 : 0", "? 0 : 1"))]),
    "no-wood": (T, [(HUD, WOODBLIT, "")]),
    "art-keys-on-current-selection": (T, [(INPUT, KEY, "    const std::optional<int> unitIdx = ownSideSelection();\n")]),
    # ButtonBar2's 0x503 (0048a110), painted after ButtonBar1's
    "no-bb2-wood": (T, [(HUD, BB2WOOD, "")]),
    "no-bb2-tent": (T, [(HUD, TENT, "")]),
    "digin-cut-inverted": (T, [(HUD, DIGCUT, DIGCUT.replace("? 1 : 0", "? 0 : 1"))]),
    "engineer-cuts-ignored": (T, [(HUD, DIGCUT, "            drawCut(kDigInCuts[art.digIn ? 1 : 0]);\n")]),
    "rest-cut-inverted": (T, [(HUD, RESTCUT, RESTCUT.replace("? 1 : 0", "? 0 : 1"))]),
    "formation-cut-inverted": (T, [(HUD, FORMCUT, FORMCUT.replace("? 1 : 0", "? 0 : 1"))]),
    "undo-disabled-cut-missing": (T, [(HUD, UNDO, "")]),
    "undo-disabled-cut-inverted": (T, [(HUD, UNDO, UNDO.replace("!undoEnabled_", "undoEnabled_"))]),
    # #280: the ladder's OK runs 00485090 (004bc930 0x367) on a click, Enter or Space
    "ladder-enter-no-flash": (T, [(MODAL, "            pressOk();\n", "            confirm();\n")]),
    "ladder-click-no-flash": (T, [(MODAL, "[this]() { pressOk(); }", "[this]() { confirm(); }")]),
    "ladder-no-sound": (T, [(MODAL, "    if (pressSound_) pressSound_();  // 00485090's audio_PlaySfx(3,1): Butpress\n", "")]),
    "ladder-ok-not-drawn-pressed": (T, [(MODAL, "    ok_->setHeld(okPress_.pressedShowing());\n", "")]),
    "ladder-input-not-held": (T, [(MODAL, "        okPress_.defer(e);\n        return;\n", "")]),
    "ladder-held-input-dropped": (T, [(BATTLE, "onResupplyModalDismissed(c); }, *queued);", "onResupplyModalDismissed(c); }, {});")]),
    "ladder-menu-bar-not-held": (T, [(BATTLE, "    if (resupplyOkFlashing()) {\n        resupplyModal_->handleEvent(ctx, e);\n        return;\n    }\n", "")]),
    "ladder-screen-no-sound": (T, [(BATTLE, "    resupplyModal_->setPressSound([this]() { input_.playRow(kSoundFxButpressRow); });\n", "")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s56_hud.log"), "a")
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
