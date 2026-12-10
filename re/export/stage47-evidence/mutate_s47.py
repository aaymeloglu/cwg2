"""Mutation check for Stage 47 (coordinator lane): the Command Tent gates (#246) and the campaign end's
disabled arrows (#198). Each mutant must fail a test under its filter.
Usage: mutate_s47.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s47.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

BATTLE = "engine/src/shell/screens/battle_screen.cpp"
BATTLE_H = "engine/src/shell/screens/battle_screen.h"
END = "engine/src/shell/screens/campaign_end_screen.cpp"

TENT = "#246*"
ARROWS = "campaign end:*"

MENU_GATE = "            if (!commandTentMenuRefused()) openCommandTent(ctx);\n"
BUTTON_GATE = "            if (panelClicksRefused()) return;\n            input_.playRow(kSoundFxButpressRow);\n            openCommandTent(ctx);\n"
FLAG = "        return (!hotseat && model_.state.currentSide != model_.playerSide) || panelClicksRefused();\n"
TENT_SIDE = "    auto tent = std::make_unique<CommandTentScreen>(model_.state.currentSide);\n"
CTRL_C = "            case 'C':\n                // Ctrl+C, 0x9c74 Command Tent (#246): the menu item's own gates.\n                dispatchMenuCommand(ctx, menu_cmd::kCommandTent);\n                break;\n"
UP = "        if (canScrollUp()) put(kUpSprite, kUpArrow);\n"
DOWN = "        if (canScrollDown()) put(kDownSprite, kDownArrow);\n"

MUTANTS = {
    "menu-ungated": (TENT, [(BATTLE, MENU_GATE, "            openCommandTent(ctx);\n")]),
    "button-ungated": (TENT, [(BATTLE, BUTTON_GATE, BUTTON_GATE.replace("            if (panelClicksRefused()) return;\n", ""))]),
    "button-takes-menu-gate": (TENT, [(BATTLE, BUTTON_GATE, BUTTON_GATE.replace("panelClicksRefused()", "commandTentMenuRefused()"))]),
    "menu-no-side-flag": (TENT, [(BATTLE_H, FLAG, "        return panelClicksRefused();\n")]),
    "menu-no-004869b0": (TENT, [(BATTLE_H, FLAG, FLAG.replace(" || panelClicksRefused()", ""))]),
    "menu-hotseat-uses-picked-side": (TENT, [(BATTLE_H, FLAG, FLAG.replace("!hotseat && ", ""))]),
    "tent-shows-picked-side": (TENT, [(BATTLE, TENT_SIDE, TENT_SIDE.replace("model_.state.currentSide", "model_.playerSide"))]),
    "ctrl-c-unwired": (TENT, [(BATTLE, CTRL_C, "")]),
    "up-drawn-when-disabled": (ARROWS, [(END, UP, "        put(kUpSprite, kUpArrow);\n")]),
    "down-drawn-when-disabled": (ARROWS, [(END, DOWN, "        put(kDownSprite, kDownArrow);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s47.log"), "a")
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
