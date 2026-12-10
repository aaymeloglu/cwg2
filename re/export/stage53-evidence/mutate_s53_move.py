"""Mutation check for Stage 53 lane move: the executor's walk voice, looped and stopped with the walk (#262),
and the per-step camera follow of a retreat move (#260). Each mutant must fail a test under its filter.
Usage: mutate_s53_move.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s53_move.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

SFX = "engine/src/shell/sfx_player.cpp"
INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
FLOW = "engine/src/rules/movement_flow.cpp"
ROUT = "engine/src/rules/rout_flight.cpp"

F = "[stage53]"
FB = "[stage53],[stage38-c]"
FR = "[stage53],[stage44]"

BOUND = "    const double seconds = double(steps) * kMoveStepSeconds;\n"
WRAP = "        cursor %= samples.size();\n        out.push_back(samples[cursor++]);\n"
STOP = "    if (!wav) return;\n    ++walkVoiceStops_;\n"
NO_ANSWER = "is a stop of the dead 0x3e9.. ids (av.md).\n        closeOrder(pending.unitIdx);\n"
END_STEP = "        if (moveAnim_->step >= moveAnim_->path.size()) endMoveAnimation();\n"
UNDO = "    endMoveAnimation();  // a stale in-flight animation would reference a reverted state\n"
EXITED = "    endMoveAnimation();  // its unit has left the board\n"
RETREATS = "    for (const RetreatMove& move : result.retreatMoves) presentFleeWalk(move.unitIdx, move.hexes);\n"
RETREAT_FOLLOW = "    for (const int hexId : hexes) recenterCameraIfHexOutsideViewport(hexId);\n"
STEPPED = "            if (stepped) stepped->push_back(to);\n"
FLIGHT_WALK = "        walkFleePath(state, unitIdx, stop, t, attack, FleeMode::kRoutFlight, &out.record.hexes);  // 497d68\n"

MUTANTS = {
    # #262: the bound is the walk's steps; the loop wraps; the stop reaches the player
    "bound-one-step": (F, [(INPUT, BOUND, "    const double seconds = 1.0 * kMoveStepSeconds;\n")]),
    "loop-no-wrap": (F, [(SFX, WRAP, "        if (cursor >= samples.size()) break;\n        out.push_back(samples[cursor++]);\n")]),
    "stop-not-counted": (F, [(INPUT, STOP, "    if (!wav) return;\n")]),
    "zero-steps-plays": (F, [(INPUT, "    if (steps == 0) {\n", "    if (false) {\n")]),
    "move-overwrites-voice": (F, [(INPUT, "    if (moveAnim_) stopWalkVoice(moveAnim_->voice);\n", "")]),
    "player-stop-empty": (F, [(SFX, "        if (v.name == wavName) v = Voice{};\n", "        (void)v;\n")]),
    # #262: every end of the M order's walk stops its voice
    "walk-end-no-stop": (F, [(BATTLE, END_STEP, END_STEP.replace("endMoveAnimation()", "moveAnim_.reset()"))]),
    "undo-no-stop": (F, [(BATTLE, UNDO, UNDO.replace("endMoveAnimation()", "moveAnim_.reset()"))]),
    "exit-yes-no-stop": (FB, [(BATTLE, EXITED, EXITED.replace("endMoveAnimation()", "moveAnim_.reset()"))]),
    # #262 (V5): No plays nothing after the board-exit modal (Stage 38's held voice)
    "exit-no-replays-voice": (FB, [(INPUT, NO_ANSWER, NO_ANSWER.replace("        closeOrder", "        playUnitVoice(pending.unitIdx, SoundFxAction::kMovement);\n        closeOrder"))]),
    # #260: each stepped hex is tested, not only the last; no centre before the walk
    "follow-end-hex-only": (F, [(BATTLE, RETREAT_FOLLOW, "    if (!hexes.empty()) recenterCameraIfHexOutsideViewport(hexes.back());\n")]),
    "retreat-centres-first": (F, [(BATTLE, RETREATS, "    for (const RetreatMove& move : result.retreatMoves) {\n        centerCameraOnHex(model_.state.units[size_t(move.unitIdx)].hexId);\n        presentFleeWalk(move.unitIdx, move.hexes);\n    }\n")]),
    "retreat-no-follow": (F, [(BATTLE, RETREATS, "    for (const RetreatMove& move : result.retreatMoves) presentFleeWalk(move.unitIdx, {});\n")]),
    "flight-end-hex-only": (FR, [(BATTLE, "        presentFleeWalk(f.unitIdx, f.hexes);\n", "        presentFleeWalk(f.unitIdx, {});\n        recenterCameraIfHexOutsideViewport(f.toHexId);\n")]),
    # #260 #262: the stepped hexes are recorded for the retreat and the flight
    "walk-records-nothing": (FR, [(FLOW, STEPPED, "")]),
    "flight-records-nothing": (FR, [(ROUT, FLIGHT_WALK, FLIGHT_WALK.replace(", &out.record.hexes", ""))]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s53_move.log"), "a")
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
