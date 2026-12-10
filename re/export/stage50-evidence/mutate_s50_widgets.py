"""Mutation check for Stage 50 lane A: the ui.c widget list on the campaign end and hospital screens (#199).
Each mutant must fail a test under its filter.
Usage: mutate_s50_widgets.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s50_widgets.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

LIST = "engine/src/shell/ui_widget_list.cpp"
LIST_H = "engine/src/shell/ui_widget_list.h"
HOSP = "engine/src/shell/screens/hospital_report_screen.cpp"
CEND = "engine/src/shell/screens/campaign_end_screen.cpp"

F = "[s50-widgets],[hospital],[stage39-c]"

RIGHT = "    return r.x <= px && r.y <= py && px <= r.x + r.w && py <= r.y + r.h;\n"
GATE = "    if (!(nowMs - lastMs > gapMs)) return false;\n"
PRESS = "                w.pressed = true;  // 448445 / 4484fd\n"
PRESS_POST = "                return w.kind == Kind::kArrow ? w.command : kNone;  // 448510: the arrow posts at once\n"
UP_POST = "            if (w.kind == Kind::kButton && widgetHit(w.rect, e.x, e.y)) posted = w.command;\n"
REPEAT = "    const int posted = widgetRepeatDue(w.lastRepeatMs, nowMs_, kArrowRepeatMs) ? w.command : kNone;\n"
TAP = "            if (w.kind == Kind::kArrow && !idledSincePress_) posted = idle();\n"
MOVE = "                w.pressed = widgetHit(w.rect, e.x, e.y);\n"
RIGHT_BTN = "    if (e.rightButton) return kNone;\n"
SPRITE = "firstSprite + (pressed(i) ? 1 : 0); }"
CEND_DISPATCH = "    command(widgets_.handleEvent(e));\n    if (e.type != UiEvent::MouseDown) return;\n"
CEND_UPDATE = "void CampaignEndScreen::update(AppContext&, double dtSeconds) { command(widgets_.update(dtSeconds)); }\n"
HOSP_UPDATE = "void HospitalReportScreen::update(AppContext& ctx, double dtSeconds) { command(ctx, widgets_.update(dtSeconds)); }\n"
HOSP_GATE = "            if (canScrollDown()) ++scroll_;\n            break;\n"

MUTANTS = {
    # 00447d00: inclusive on the right and bottom
    "hit-right-exclusive": (F, [(LIST, RIGHT, RIGHT.replace("px <= r.x + r.w", "px < r.x + r.w"))]),
    "hit-bottom-exclusive": (F, [(LIST, RIGHT, RIGHT.replace("py <= r.y + r.h", "py < r.y + r.h"))]),
    # 004485b0: strictly more than the gap
    "repeat-gate-ge": (F, [(LIST, GATE, GATE.replace(">", ">="))]),
    # 004484d0: the press posts and does not stamp +0x2c; the repeat ignores the pointer
    "press-stamps-timer": (F, [(LIST, PRESS, PRESS + "                w.lastRepeatMs = nowMs_;\n")]),
    "arrow-no-post-on-press": (F, [(LIST, PRESS_POST, "                return kNone;\n")]),
    "repeat-gated-on-pointer": (F, [(LIST, REPEAT, REPEAT.replace("widgetRepeatDue(", "widgetHit(w.rect, mouseX_, mouseY_) && widgetRepeatDue("))]),
    "no-tap-idle-pass": (F, [(LIST, TAP, "")]),
    # Not a mutant: the idle pass's pressed = hit(pointer) (448586). Every port event that moves the cached
    # pointer while a widget is captured is a MouseMove, which sets the same look first, so dropping it
    # changes nothing. Run once as "idle-look-not-following": survived.
    # 00448400: the button posts on the button-up inside, not on the press
    "button-posts-on-press": (F, [(LIST, PRESS_POST, "                return w.command;\n")]),
    "button-up-anywhere": (F, [(LIST, UP_POST, "            if (w.kind == Kind::kButton) posted = w.command;\n")]),
    # 0x200 to the captured widget
    "move-look-not-following": (F, [(LIST, MOVE, "")]),
    # 00447d60: left button only
    "right-button-captures": (F, [(LIST, RIGHT_BTN, "")]),
    # 00448210: sprite + 1 while pressed
    "no-pressed-cut": (F, [(LIST_H, SPRITE, "firstSprite; }")]),
    # The screens: 004015a0 runs on a click an arrow took; the idle pass reaches the widgets; 0x508 gates
    "campaign-end-arrow-swallows-click": (F, [(CEND, CEND_DISPATCH,
        "    if (const int c = widgets_.handleEvent(e); c != UiWidgetList::kNone) {\n        command(c);\n        return;\n    }\n    if (e.type != UiEvent::MouseDown) return;\n")]),
    "campaign-end-no-idle": (F, [(CEND, CEND_UPDATE, "void CampaignEndScreen::update(AppContext&, double dtSeconds) { widgets_.update(dtSeconds); }\n")]),
    "hospital-no-idle": (F, [(HOSP, HOSP_UPDATE, "void HospitalReportScreen::update(AppContext&, double dtSeconds) { widgets_.update(dtSeconds); }\n")]),
    "hospital-down-ungated": (F, [(HOSP, HOSP_GATE, "            ++scroll_;\n            break;\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s50_widgets.log"), "a")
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
