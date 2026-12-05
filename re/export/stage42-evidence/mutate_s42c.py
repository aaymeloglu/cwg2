"""Mutation check for Stage 42 lane C: the Armory screen's gates.
Each mutant must fail a test under its filter.
Usage: mutate_s42c.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/ on lane C's branch, merged with lanes A and B (the screen's
tests drive it over fake ArmoryCalls; the BULL1 case runs lane A's rules). Run it in a scratch worktree. Results append to mutate_s42c.log. Run with CWG2_DATA
set: the corpus cases must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

SCREEN = "engine/src/shell/screens/armory_screen.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
F = "[stage42]"  # lanes A and B are merged in: the [stage42-merge] case runs
MUTANTS = {
    # AS §1's port rule: no cascade while a stepper is held
    "cascade-while-held": (F, [(SCREEN, "    if (held == steppers_.end() && !endedHold) cascadeCheck(s);\n", "    cascadeCheck(s);\n")]),
    # 004cf560: 681 refuses every purchase mid-battle
    "mid-battle-purchase-allowed": (F, [(SCREEN, "    if (midBattle_) {\n        if (ctx.screens) ctx.screens->showNotice(ctx, kMidBattleRefusalText);",
                                         "    if (false) {\n        if (ctx.screens) ctx.screens->showNotice(ctx, kMidBattleRefusalText);")]),
    # bytes 4cb9d4: between battles done asks 399 before the reload
    "no-399-between-battles": (F, [(SCREEN, "            if (!midBattle_) {\n                confirm399_",
                                    "            if (false) {\n                confirm399_")]),
    # cases 7/8/9: a closed Dismiss gate plays SFX 4
    "dismiss-no-sfx4": (F, [(SCREEN, "        playSfx(ctx, kSoundFxNoSirRow);\n", "")]),
    # [0x4fe53c]: the tips once per run; 00486b50: No writes hideWPInstructions
    "tips-every-open": (F, [(SCREEN, "    g_tipsShown = true;\n", "")]),
    "tips-no-pref-write": (F, [(SCREEN, "                ctx.prefs->hideWPInstructions = true;\n", "")]),
    # the mid-battle close restores the battle palette WEAP_BIG overwrote (lane D's load)
    "armory-close-keeps-palette": (F, [(BATTLE, "        c.palette.setMaster(battlePalette_);\n", "")]),
    # the fix round: a left button-up ends every hold, a right one none; a tap steps once; the replay
    # queue survives a replayed flash
    "button-up-under-modal-keeps-hold": (F, [(SCREEN, "    if (e.type == UiEvent::MouseUp && !e.rightButton)\n        for (ArmoryStepper& st",
                                              "    if (e.type == UiEvent::MouseUp && !e.rightButton && !tips_ && !confirm399_)\n        for (ArmoryStepper& st")]),
    "right-button-up-releases": (F, [(SCREEN, "    if (e.type == UiEvent::MouseUp && !e.rightButton)\n", "    if (e.type == UiEvent::MouseUp)\n")]),
    "tap-no-step": (F, [(SCREEN, "    if (captured_ && !steppedSincePress_) step(px, py, nowMs);\n", "")]),
    "replay-drops-queue": (F, [(SCREEN, "            if (done_) break;\n            handleEvent(ctx, q);", "            if (done_ || flash_) break;\n            handleEvent(ctx, q);")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s42c.log"), "a")
def say(line):
    print(line); log.write(line + "\n"); log.flush()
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane C merged with A and B)")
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
