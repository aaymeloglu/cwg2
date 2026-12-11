"""Mutation check for Stage 55 lane shell: the left-only screens (#290) and the phase-change input drain (#294).
Each mutant must fail a test under its filter.
Usage: mutate_s55_shell.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s55_shell.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

SCR = "engine/src/shell/screens/"
TENT, CRED, REP, BRIEF = SCR + "command_tent_screen.cpp", SCR + "credits_screen.cpp", SCR + "report_screen.cpp", SCR + "briefing_screen.cpp"
SCEN, CAMP, LOAD = SCR + "scenario_select_screen.cpp", SCR + "campaign_select_screen.cpp", SCR + "load_save_screen.cpp"
UTIL, MGR = "engine/src/shell/input_util.cpp", "engine/src/shell/screen_manager.cpp"
T = "[stage55]"

PENDING = "    if (hasPending_ && e.type != UiEvent::MouseMove && e.type != UiEvent::MouseWheel) return;\n"
ENTRY = "    if (drainInput_) drainInput_();\n    if (current_) {"
LAST = "playMusic(ctx, track);\n    if (drainInput_) drainInput_();\n"

MUTANTS = {
    # #290: each left-only procedure's guard
    "tent-right-routes": (T, [(TENT, "MouseDown && !e.rightButton) route", "MouseDown) route")]),
    "credits-right-ends": (T, [(CRED, "(e.type == UiEvent::MouseDown && !e.rightButton))", "e.type == UiEvent::MouseDown)")]),
    "report-right-mid-dismisses": (T, [(REP, "    if (e.rightButton) return;\n", "    if (e.rightButton && inputs_.mode == ReportMode::kEndgame) return;\n")]),
    "briefing-right-acts": (T, [(BRIEF, "e.type != UiEvent::MouseDown || e.rightButton", "e.type != UiEvent::MouseDown")]),
    "scenario-right-acts": (T, [(SCEN, "MouseDown && !e.rightButton) onClick", "MouseDown) onClick")]),
    "campaign-right-acts": (T, [(CAMP, "MouseDown && !e.rightButton) {", "MouseDown) {")]),
    "loadsave-right-acts": (T, [(LOAD, "MouseDown && !e.rightButton) onClick", "MouseDown) onClick")]),
    "movie-right-skips": (T, [(UTIL, "return sdlButton == SDL_BUTTON_LEFT; }", "return sdlButton == SDL_BUTTON_LEFT || sdlButton == SDL_BUTTON_RIGHT; }")]),
    "poll-uses-shell-buttons": (T, [(UTIL, "if (isMovieSkipButton(e.button.button)) skip = true;", "if (isShellMouseButton(e.button.button)) skip = true;")]),
    # #294: the pending drop, the two drains, the flush ranges
    "no-pending-drop": (T, [(MGR, PENDING, "")]),
    "pending-drops-motion": (T, [(MGR, PENDING, "    if (hasPending_ && e.type != UiEvent::MouseWheel) return;\n")]),
    "no-entry-drain": (T, [(MGR, ENTRY, "    if (current_) {")]),
    "no-final-drain": (T, [(MGR, LAST, "playMusic(ctx, track);\n")]),
    "flush-keeps-keys": (T, [(UTIL, "    SDL_FlushEvents(SDL_KEYDOWN, SDL_TEXTINPUT);\n", "")]),
    "flush-keeps-buttons": (T, [(UTIL, "    SDL_FlushEvents(SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP);\n", "")]),
    "flush-drops-motion": (T, [(UTIL, "SDL_FlushEvents(SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP)", "SDL_FlushEvents(SDL_MOUSEMOTION, SDL_MOUSEBUTTONUP)")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s55_shell.log"), "a")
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
