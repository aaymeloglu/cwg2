"""Mutation check for Stage 36: #146 (the day/night crossing gate in finishEndTurn, loadPeriodArt, enter()'s
flag, the per-advance music re-pick) and #134 (the thumbnail sheet picked per paint). Each mutant must fail a
[stage36] test, except those marked EQUIVALENT, which are expected to survive.
Usage: mutate_s36.py <worktree root> [mutant-name ...]   (no names: every mutant)
CWG2_DATA must point at the game data, or a corpus case skips (the baseline refuses a skip).
Results append to mutate_s36.log."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
SCREEN = "engine/src/shell/screens/battle_screen.cpp"
HUD = "engine/src/shell/screens/battle_hud.cpp"

GATE = "                loadPeriodArt(ctx, night);\n            } catch"
TRY = ("            try {\n                loadPeriodArt(ctx, night);\n            } catch (const std::exception& e) {\n"
       "                std::fprintf(stderr, \"cwg2: day/night art not reloaded: %s\\n\", e.what());\n            }\n")
PAGES = "        (void)tiles.cellForTileId(hex.tileId);\n        for (const int overlay : hex.list3) (void)tiles.cellForTileId(overlay);\n"
RANGE = "    ctx.palette.setRange(battlePalette_, 10, 0xec);\n"
MUSIC_CALL = "    playBattleMusic(ctx, model_.night);\n    playTurnScheduleCue"
ADV = "    if (result.turnAdvanced) {\n"
ENTER = "        loadPeriodArt(ctx, TurnController::isNight(ctx.paths, model_.set.info, model_.state));\n"

F = "[stage36]"
MUTANTS = {
    "gate-inverted": (F, [(SCREEN, "        if (night != model_.night) {\n", "        if (night == model_.night) {\n")]),
    "gate-not-night": (F, [(SCREEN, GATE, "                loadPeriodArt(ctx, !night);\n            } catch")]),
    "gate-always": (F, [(SCREEN, "        if (night != model_.night) {\n", "        {\n")]),
    "no-crossing-call": (F, [(SCREEN, GATE, "            } catch")]),
    "no-catch": (F, [(SCREEN, TRY, "            loadPeriodArt(ctx, night);\n")]),
    "no-page-decode": (F, [(SCREEN, PAGES, "")]),
    "no-model-night": (F, [(SCREEN, "    model_.night = night;\n}\n", "}\n")]),
    "no-battle-palette": (F, [(SCREEN, "    battlePalette_ = ctx.palette.master();\n", "")]),
    "no-palette-reinstall": (F, [(SCREEN, RANGE, "")]),
    "enter-stored-flag": (F, [(SCREEN, ENTER, "        loadPeriodArt(ctx, model_.night);\n")]),
    "no-advance-music": (F, [(SCREEN, MUSIC_CALL, "    playTurnScheduleCue")]),
    "hud-day-sheet": (F, [(HUD, "blitImageRect(fb, terrainSheets_[night],", "blitImageRect(fb, terrainSheets_[false],")]),
    # EQUIVALENT: isNight depends only on state.turn, so a half that does not advance never differs
    # from the loaded flag. The conjunct only spares a TURNTIME read on the other half.
    "EQUIVALENT-no-turnAdvanced": (F, [(SCREEN, ADV, "    {\n")]),
    # KNOWN GAP: the music re-pick moved above the crossing block plays the old period's list for the
    # crossing half. A MusicPlayer with no device cannot tell which list it was asked for, so no test
    # sees it; the ordering is stated at the call site.
    "GAP-music-before-reload": (F, [(SCREEN, MUSIC_CALL, "    playTurnScheduleCue"),
                                    (SCREEN, ADV, "    playBattleMusic(ctx, model_.night);\n" + ADV)]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s36.log"), "a")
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
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r} (CWG2_DATA?)"
    say(f"baseline {filt}: {n} test cases pass")
say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {subprocess.run(['git', '-C', str(root), 'rev-parse', '--short', 'HEAD'], capture_output=True, text=True, errors="replace").stdout.strip()}")
subprocess.run(build, check=True, capture_output=True)
for filt in dict.fromkeys(MUTANTS[n][0] for n in names): baseline(filt)
results = {}
try:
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
sys.exit(0 if all(v.startswith("killed") or (n.startswith(("EQUIVALENT", "GAP")) and v == "SURVIVED")
                   for n, v in results.items()) else 1)
