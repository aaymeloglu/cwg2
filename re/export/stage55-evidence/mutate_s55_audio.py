"""Mutation check for Stage 55 lane audio: a start ends the same sound first (#298), and the clip queue holds
for the snapped walks, then ends every sound (#300). Each mutant must fail a test under its filter.
Usage: mutate_s55_audio.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s55_audio.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

SFX = "engine/src/shell/sfx_player.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"

F = "[stage55],[stage53]"

STARTSTOP = "    stop(wavName);  // 004af510 4af545: 004af5f0 before the slot is taken\n"
STOPALL_BODY = "void SfxPlayer::stopAll() {\n    for (Voice& v : voices_) v = Voice{};\n"
HOLD = "    if (holdSeconds > 0 && ctx.holdAudio) ctx.holdAudio(holdSeconds);\n"
STOPALL = "    if (ctx.sfx) ctx.sfx->stopAll();\n"
NOCLIP = "    if (std::none_of(steps.begin(), steps.end(), isClip)) return;\n"
FLIGHTS = "    holdSeconds = std::max(holdSeconds, presentRoutFlights(result.routFlights));\n"
MOVES = "        holdSeconds = std::max(holdSeconds, presentFleeWalk(move.unitIdx, move.hexes));\n"
RANGED = "    if (result.dispatch == CombatDispatch::kRangedMutual) holdSeconds = std::max(holdSeconds, kRangedFireSeconds);\n"
APPROACH = "    if (moveAnim_)\n        holdSeconds = std::max("

MUTANTS = {
    # #298: 004af510's 004af5f0 call (4af545)
    "start-no-stop": (F, [(SFX, STARTSTOP, "")]),
    "start-stops-only-loops": (F, [(SFX, STARTSTOP, "    if (loop) stop(wavName);\n")]),
    # #300: 00403aa0 403d37 (audio_StopSfxAll), the walks before 00404260, 00404260's clips-on gate
    "stopall-empty": (F, [(SFX, STOPALL_BODY, "void SfxPlayer::stopAll() {\n")]),
    "no-stopall": (F, [(BATTLE, STOPALL, "")]),
    "stopall-before-hold": (F, [(BATTLE, HOLD, STOPALL + HOLD)]),
    "no-hold": (F, [(BATTLE, HOLD, "")]),
    "hold-sums-walks": (F, [(BATTLE, FLIGHTS, "    holdSeconds += presentRoutFlights(result.routFlights);\n")]),
    "hold-ignores-flights": (F, [(BATTLE, FLIGHTS, "    presentRoutFlights(result.routFlights);\n")]),
    "hold-ignores-moves": (F, [(BATTLE, MOVES, "        presentFleeWalk(move.unitIdx, move.hexes);\n")]),
    "stops-with-clips-off": (F, [(BATTLE, NOCLIP, "")]),
    # Whole-stage audit: 00490430's 3 / 300 / 7 / 300 (4909b5..490bc1) and the approach walk (#299)
    "no-ranged-hold": (F, [(BATTLE, RANGED, "")]),
    "ranged-hold-any-dispatch": (F, [(BATTLE, RANGED, RANGED.replace("result.dispatch == CombatDispatch::kRangedMutual", "true"))]),
    "ranged-hold-one-delay": (F, [(BATTLE, RANGED, RANGED.replace("kRangedFireSeconds", "kRangedFireSeconds / 2"))]),
    "no-approach-hold": (F, [(BATTLE, APPROACH, "    if (false)\n        holdSeconds = std::max(")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s55_audio.log"), "a")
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
