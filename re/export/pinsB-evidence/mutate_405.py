"""Mutation check for #405: the disabled frame drops clicks and hover on every computer half everywhere
but the owned Overview popup (strip, map, menu bar), and edge scroll keeps running. Each mutant must fail a test under its filter.
Usage: mutate_405.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_405.log. Pattern: stage45-evidence/mutate_s45.py."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

BATTLE = "engine/src/shell/screens/battle_screen.cpp"
HUD = "engine/src/shell/screens/battle_hud.h"

F = "[hud405],[battle_screen],[menu249]"

GATE = ("    if (aiControlsCurrentSide() && (e.type == UiEvent::MouseDown || e.type == UiEvent::MouseMove) &&\n"
        "        !hud_.overviewTakesMouse(e.x, e.y)) {\n")
OVERVIEW = "    bool overviewTakesMouse(int x, int y) const { return minimapDragging_ || minimapRect().contains(x, y); }\n"
EDGE = "        aiDriver_->tick(ctx);\n        edgeScroll(ctx, dtSeconds);\n"
SPARE = "        !hud_.overviewTakesMouse(e.x, e.y)) {"
HUD_CPP = "engine/src/shell/screens/battle_hud.cpp"
OVERVIEW_PRESS = "    if (e.type == UiEvent::MouseDown && hud_.minimapRect().contains(e.x, e.y)) return;\n"
HOVER = "    if (minimapRect().contains(hoverX_, hoverY_)) return -1;  // the Overview floats above the bars\n"
CLEAR = ("    if (aiDriver_ && aiControlsCurrentSide()) {\n"
         "        hud_.clearHover();  // a hint left from the human's half must not hide the computer's status (#405)\n")
BATTLE_F = F
MENU_GATE = "    if (menuBar_.barVisible() && !onOverview) {\n"
CANCEL = "    if (aiControlsCurrentSide()) menuBar_.closeMenu();\n"

MUTANTS = {
    # The frame gate in routeEvent: when it applies, and which events
    "gate-dropped": (F, [(BATTLE, GATE, GATE.replace("aiControlsCurrentSide() &&", "false &&"))]),
    "gate-every-half": (F, [(BATTLE, GATE, GATE.replace("aiControlsCurrentSide() &&", "true &&"))]),
    "gate-no-hover": (F, [(BATTLE, GATE, GATE.replace(" || e.type == UiEvent::MouseMove", ""))]),
    "gate-no-click": (F, [(BATTLE, GATE, GATE.replace("e.type == UiEvent::MouseDown || ", ""))]),
    # Where it applies: everything but the owned Overview
    "gate-spares-strip": (F, [(BATTLE, GATE, GATE.replace(SPARE, SPARE[:-3] + " &&\n        !BattleHud::bottomBarRect().contains(e.x, e.y)) {"))]),
    "gate-spares-map-right-click": (F, [(BATTLE, GATE, GATE.replace(SPARE, SPARE[:-3] + " && !e.rightButton) {"))]),
    "gate-spares-menu-bar": (F, [(BATTLE, GATE, GATE.replace(SPARE, SPARE[:-3] + " &&\n        !(menuBar_.barVisible() && e.y < MenuBar::kHeight)) {"))]),
    "overview-rect-not-exempt": (F, [(HUD, OVERVIEW, OVERVIEW.replace(" || minimapRect().contains(x, y)", ""))]),
    "overview-drag-not-exempt": (F, [(HUD, OVERVIEW, OVERVIEW.replace("minimapDragging_ || ", ""))]),
    # The Overview is topmost: a press on it goes no further, and hover over it shows no button hint
    "overview-press-falls-through": (BATTLE_F, [(BATTLE, OVERVIEW_PRESS, "")]),
    "overview-hover-shows-button-hint": (F, [(HUD_CPP, HOVER, "")]),
    # A hint from the human's half gives way to the computer's status text
    "hover-kept-on-computer-half": (F, [(BATTLE, CLEAR, CLEAR.replace("        hud_.clearHover();  // a hint left from the human's half must not hide the computer's status (#405)\n", ""))]),
    # The Overview sits above the frame's menu bar
    "menu-bar-above-overview": (F, [(BATTLE, MENU_GATE, MENU_GATE.replace(" && !onOverview", ""))]),
    # WM_CANCELMODE at a computer handover closes an open dropdown
    "dropdown-survives-handover": (F, [(BATTLE, CANCEL, "")]),
    # Edge scroll keeps running on a computer half (004d2eb0 from main_IdleTick)
    "edge-scroll-stops-on-computer-half": (F, [(BATTLE, EDGE, "        aiDriver_->tick(ctx);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown

log = open(pathlib.Path(__file__).with_name("mutate_405.log"), "a")
def say(line):
    print(line, flush=True); log.write(line + "\n"); log.flush()
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
def tests(build, filt):
    return [str(build / "cwg2_tests"), filt]

def baseline(filt):
    """The clean tree must pass with a non-empty match and no skip, or every 'killed' is vacuous."""
    ls = subprocess.run(tests(root / "build", filt) + ["--list-tests"], capture_output=True, text=True,
                        errors="replace").stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(tests(root / "build", filt), capture_output=True, text=True, errors="replace")
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    say(f"baseline {filt}: {n} test cases pass")

build_cmd = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}

def run_mutant(name):
    """Mutates the tree in place, builds incrementally, runs the filter, restores the sources."""
    filt, edits = MUTANTS[name]
    texts = dict(originals)
    for f, old, new in edits:
        assert texts[f].count(old) == 1, (name, f, old)
        texts[f] = texts[f].replace(old, new)
    for f, _, _ in edits: (root / f).write_text(texts[f])
    b = subprocess.run(build_cmd, capture_output=True)
    for f, _, _ in edits: (root / f).write_text(originals[f])
    if b.returncode != 0: return "BUILD FAIL"
    t = subprocess.run(tests(root / "build", filt), capture_output=True, text=True, errors="replace")
    failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
    return ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"

head = git("rev-parse", "--short", "HEAD").stdout.strip()
say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head}: {' '.join(only) or 'every mutant'}")
subprocess.run(build_cmd, check=True, capture_output=True)
for filt in dict.fromkeys(MUTANTS[n][0] for n in names): baseline(filt)
results = {}
try:
    for name in names:
        results[name] = run_mutant(name)
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build_cmd, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
