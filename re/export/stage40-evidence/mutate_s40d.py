"""Mutation check for Stage 40 lane D: the hospital report screen 0x3d8 (pins-interlude §4).
Each mutant must fail a [hospital] test. Gates: the tab anchor, the 27-line page, the scroll gates,
done on a left click on its rect only,
sample 3 before the continue, and the carve.
Usage: mutate_s40d.py <worktree root> [mutant-name ...]   (no names: every mutant)
Results append to mutate_s40d.log. Run with CWG2_DATA set: the corpus cases must not skip."""
import datetime, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
CPP = "engine/src/shell/screens/hospital_report_screen.cpp"
HDR = "engine/src/shell/screens/hospital_report_screen.h"
FONT = "engine/src/ui/font_atlas.cpp"

TAB = "            anchor += kTabStep;\n"
PAGE = "y + kLineAdvance <= kTextRect.y + kTextRect.h; ++i) {"
RECT = "constexpr Rect kTextRect{71, 45, 622 - 71, 429 - 45};"
DOWN_GATE = "bool canScrollDown() const { return scroll_ + visibleLines() < lineCount(); }"
UP_GATE = "bool canScrollUp() const { return scroll_ != 0; }"
DOWN_CLICK = "        if (canScrollDown()) ++scroll_;  // cmd 2\n"
LEFT_ONLY = "    if (e.type != UiEvent::MouseDown || e.rightButton) return;\n"
DONE_HIT = "    } else if (kDone.contains(e.x, e.y)) {\n"
DONE_RECT = "constexpr Rect kDone{590, 439, 42, 19};"
CONTINUE = "    continueAfterHospitalReport(ctx);\n"
ONCE = "    if (doneCount_ > 0) return;  // the phase is already leaving\n"
REPEAT = "        if (!e.isRepeat && (e.keycode"
DIM = "        if (canScrollDown()) put(kDownSprite, kDownArrow);\n"
SAMPLE = "    if (const std::string* wav = soundFx_.rowFilename(kSoundFxButpressRow)) {\n"
KEY1 = "        pal[1] = Color{0, 0, 0};\n"
WRAP = "wrapCentered(*font_, text_, kTextRect.w)"
CARVE = "    /*primaryCol=*/0,  /*primaryRow=*/0x41, /*extCol=*/0xe0, /*extRow=*/0x5d,"

F = "[hospital]"
MUTANTS = {
    # the tab anchor (4d60e8..4d60fe)
    "tab-from-pen": (F, [(CPP, TAB, "            anchor = std::max(anchor + kTabStep, anchor + font_->textWidth(line.substr(from, k - from)));\n")]),
    "tab-step-181": (F, [(HDR, "static constexpr int kTabStep = 180;", "static constexpr int kTabStep = 181;")]),
    # the 27-line page
    "page-draws-28th": (F, [(CPP, PAGE, "y <= kTextRect.y + kTextRect.h; ++i) {")]),
    "page-rect-taller": (F, [(CPP, RECT, "constexpr Rect kTextRect{71, 45, 622 - 71, 443 - 45};")]),
    "wrap-narrower": (F, [(CPP, WRAP, "wrapCentered(*font_, text_, kTextRect.w - 10)")]),
    # the scroll gates (004012d0 / 004012e0)
    "down-gate-le": (F, [(HDR, DOWN_GATE, DOWN_GATE.replace(" < lineCount()", " <= lineCount()"))]),
    "up-gate-always": (F, [(HDR, UP_GATE, "bool canScrollUp() const { return true; }")]),
    "down-click-ungated": (F, [(CPP, DOWN_CLICK, "        ++scroll_;  // cmd 2\n")]),
    "disabled-arrow-drawn": (F, [(CPP, DIM, "        put(kDownSprite + (canScrollDown() ? 0 : 1), kDownArrow);\n")]),
    "arrow-drawn-unconditionally": (F, [(CPP, DIM, "        put(kDownSprite, kDownArrow);\n")]),
    "carve-row-0x42": (F, [(FONT, CARVE, CARVE.replace("0x41", "0x42"))]),
    # done: a left click on its rect, once
    "right-click-acts": (F, [(CPP, LEFT_ONLY, "    if (e.type != UiEvent::MouseDown) return;\n")]),
    "done-anywhere": (F, [(CPP, DONE_HIT, "    } else {\n")]),
    "done-rect-reportscreen": (F, [(CPP, DONE_RECT, "constexpr Rect kDone{590, 439, 35, 18};")]),
    "done-no-continue": (F, [(CPP, CONTINUE, "")]),
    "done-twice": (F, [(CPP, ONCE, "")]),
    "sample-row-4": (F, [(CPP, SAMPLE, SAMPLE.replace("kSoundFxButpressRow", "kSoundFxNoSirRow"))]),
    "sample-dropped": (F, [(CPP, SAMPLE, "    if (const std::string* wav = nullptr) {\n")]),
    "sample-after-continue": (F, [(CPP, CONTINUE, ""), (CPP, ONCE, ONCE + CONTINUE)]),
    "key-repeat-done": (F, [(CPP, REPEAT, "        if ((e.keycode")]),
    # palette and carve
    "key-band-green": (F, [(CPP, KEY1, "")]),
    "carve-row-0x23": (F, [(FONT, CARVE, CARVE.replace("0x41", "0x23"))]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s40d.log"), "a")
def say(line):
    print(line); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), filt]
def baseline(filt):
    """The clean tree must pass with a non-empty match, or every 'killed' is vacuous."""
    ls = subprocess.run(tests(filt) + ["--list-tests"], capture_output=True, text=True, errors="replace").stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(tests(filt), capture_output=True, text=True, errors="replace")
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r}"
    say(f"baseline {filt}: {n} test cases pass")
results = {}
try:
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {git('rev-parse', '--short', 'HEAD').stdout.strip()}")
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
