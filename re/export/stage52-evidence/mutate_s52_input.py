"""Mutation check for Stage 52 lane input: the mouse button on press and release (#271), the campaign end
screen's left-only exit (#270) and the Retreat clip's hex by role (#279). Each mutant must fail a test under
its filter.
Usage: mutate_s52_input.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s52_input.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

UTIL = "engine/src/shell/input_util.cpp"
WIDGET = "engine/src/ui/widget.cpp"
HUD = "engine/src/shell/screens/battle_hud.cpp"
END = "engine/src/shell/screens/campaign_end_screen.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
LIST = "engine/src/shell/ui_widget_list.cpp"

F = "[stage52]"

ONLY_LR = "bool isShellMouseButton(int sdlButton) { return sdlButton == SDL_BUTTON_LEFT || sdlButton == SDL_BUTTON_RIGHT; }\n"
UP = "    if (!down) return UiEvent::mouseUp(x, y, right);\n"
DBL = "    ev.isDouble = clicks >= 2;\n"
GROUP_UP = "            if (e.rightButton) return false;\n            Widget* target = captured_ ? captured_ : hitTest(e.x, e.y);\n            if (!target) { captured_ = nullptr; return false; }\n"
HUD_UP = "    if (e.type == UiEvent::MouseUp && !e.rightButton) {\n"
HUD_RPRESS = "        if (e.rightButton && minimapRect_.contains(e.x, e.y)) return true;\n"
END_GATE = "    if (e.type != UiEvent::MouseDown || e.rightButton) return;\n"
DEF_CLIP = "        input.defenderOutcome.retreatHexTerrain = terrainAt(model_.set.map, result.defenderHexIdAtStart);\n"
ATT_CLIP = "        input.attackerOutcome.retreatHexTerrain = terrainAt(model_.set.map, result.attackerRetreatHexId);\n"

MUTANTS = {
    # #271: only left and right map; a release keeps its button; the press keeps its double flag
    "middle-maps-as-left": (F, [(UTIL, ONLY_LR, "bool isShellMouseButton(int) { return true; }\n")]),
    "middle-allowed-not-right": (F, [(UTIL, ONLY_LR, ONLY_LR.replace("SDL_BUTTON_RIGHT", "SDL_BUTTON_MIDDLE"))]),
    "release-loses-button": (F, [(UTIL, UP, "    if (!down) return UiEvent::mouseUp(x, y);\n")]),
    "press-loses-double": (F, [(UTIL, DBL, "")]),
    # #271: the consumers of a right release (00447d60 0x202; the minimap's 004a8690 0xa1 / 004317e0 0x201)
    "group-right-release-delivered": (F, [(WIDGET, GROUP_UP, GROUP_UP.replace("            if (e.rightButton) return false;\n", ""))]),
    "hud-right-release-ends-drag": (F, [(HUD, HUD_UP, "    if (e.type == UiEvent::MouseUp) {\n")]),
    "hud-right-press-drags": (F, [(HUD, HUD_RPRESS, "        if (false && minimapRect_.contains(e.x, e.y)) return true;\n")]),
    "list-right-release-delivered": (F, [(LIST, "    if (e.rightButton) return kNone;\n", "")]),
    "hud-frame-press-no-focus": (F, [(HUD, "        if (minimapRect_.contains(e.x, e.y)) minimapFocused_ = true;\n", "")]),
    # #270: 004015f0 0x201 only
    "end-right-click-leaves": (F, [(END, END_GATE, "    if (e.type != UiEvent::MouseDown) return;\n")]),
    # #279: 498f58 queues the defender's clip on [0x519e70]; 498b38 the attacker's on the placed hex
    "defender-clip-found-hex": (F, [(BATTLE, DEF_CLIP, DEF_CLIP.replace("defenderHexIdAtStart", "defenderRetreatHexId"))]),
    "attacker-clip-symmetric": (F, [(BATTLE, ATT_CLIP, ATT_CLIP.replace("attackerRetreatHexId", "attackerHexIdAtStart"))]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s52_input.log"), "a")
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
