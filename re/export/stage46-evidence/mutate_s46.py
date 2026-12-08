"""Mutation check for Stage 46: the main-menu cursor frames (#214), the No Music gate (#184), the casualty
report's art and Taps and the tent's tune (#182), Ctrl-W (#219) and string 33 (#150). Each mutant must fail a
test under its filter. Not covered: playList starting a remembered list after its index (the start needs a
real audio device; the remembering and nextPlaylistIndex are tested). #166 (-ffp-contract=off) is a build flag; its evidence is the headless sweep.
Usage: mutate_s46.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s46.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

MENU_H = "engine/src/shell/screens/main_menu_screen.h"
MENU = "engine/src/shell/screens/main_menu_screen.cpp"
SM = "engine/src/shell/screen_manager.cpp"
REPORT = "engine/src/shell/screens/report_screen.cpp"
TENT = "engine/src/shell/screens/command_tent_screen.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
PRES = "engine/src/rules/presentation.h"

MENU_T = "[#main_menu_test]"
SM_T = "[#screen_manager_test]"
REPORT_T = "[#report_screen_test]"
BATTLE_T = "[#battle_screen_test]"
ARMORY_T = "[#armory_screen_test]"
PRES_T = "[#presentation_test]"

HAND = "constexpr int kCursorHand = 8;\n"
SWORD = "constexpr int kCursorSword = 9;\n"
EXIT = "    if (ctx.cursor) ctx.cursor->setShape(kCursorDefault);\n"
GATE = "bool musicOff(const AppContext& ctx) { return ctx.prefs && ctx.prefs->music == MusicMode::None; }\n"
PHASE = "    if (const char* track = phaseMusic(p)) playMusic(ctx, track);\n"
ART = '    if (mode == ReportMode::kMidBattle) return "GAMEOVER.LBM";\n'
TAPS = "    if (mode == ReportMode::kMidBattle) return musicFileForId(6);\n"
TENT_PLAY = "    if (const char* track = musicTrack(side_)) playMusic(ctx, track);\n"
TENT_ID = "    return musicFileForId(side == 0 ? 4 : 3);\n"
CLOSE = "            ctx.style.resolve(ctx.palette.master());\n            playBattleMusic(ctx, model_.night);\n            return;\n"
CTRL_W = "                dispatchMenuCommand(ctx, menu_cmd::kWeaponPurchase);\n"
PLAY_STOP = "    if (musicOff(ctx))\n        ctx.music->stop();\n    else\n        ctx.music->play(track);"
LIST_STOP = "    if (musicOff(ctx))\n        ctx.music->stop();\n    else if"
ARMORY = "engine/src/shell/screens/armory_screen.cpp"
ARMORY_MID = "    playMusicList(ctx, kArmoryMusic);\n"
OBJ = "    playMusic(ctx, musicFileForId(2));\n"
MP = "engine/src/shell/music_player.cpp"
MP_T = "[#music_player_test]"
REM_PLAY = "    rememberPlaylist();\n    playlist_.clear();\n"
REM_STOP = "    rememberPlaylist();\n    out_.reset();"
STR33 = "\"That unit's men could not take any more.\\nThey have all deserted.\""

MUTANTS = {
    "menu-rest-frame-0": (MENU_T, [(MENU_H, HAND, "constexpr int kCursorHand = 0;\n")]),
    "menu-hover-frame-1": (MENU_T, [(MENU_H, SWORD, "constexpr int kCursorSword = 1;\n")]),
    "menu-exit-keeps-menu-frame": (MENU_T, [(MENU, EXIT, "    if (ctx.cursor) ctx.cursor->setShape(kCursorHand);\n")]),
    "no-music-gate-dropped": (SM_T, [(SM, GATE, GATE.replace("ctx.prefs && ctx.prefs->music == MusicMode::None", "false"))]),
    "phase-music-bypasses-gate": (SM_T, [(SM, PHASE, "    if (const char* track = phaseMusic(p)) if (ctx.music) ctx.music->play(track);\n")]),
    "casualty-art-hospital": (REPORT_T, [(REPORT, ART, ART.replace("GAMEOVER", "HOSPITAL"))]),
    "casualty-no-taps": (REPORT_T, [(REPORT, TAPS, "    if (mode == ReportMode::kMidBattle) return nullptr;\n")]),
    "tent-no-music": (BATTLE_T, [(TENT, TENT_PLAY, "")]),
    "tent-sides-swapped": (BATTLE_T, [(TENT, TENT_ID, "    return musicFileForId(side == 0 ? 3 : 4);\n")]),
    "overlay-close-keeps-music": (BATTLE_T, [(BATTLE, CLOSE, CLOSE.replace("            playBattleMusic(ctx, model_.night);\n", ""))]),
    "ctrl-w-unwired": (ARMORY_T, [(BATTLE, CTRL_W, "")]),
    "ctrl-w-skips-ai-refusal": (ARMORY_T, [(BATTLE, CTRL_W, "                openArmory(ctx, OverlayTransition::kClose);\n")]),
    "play-music-none-no-stop": (SM_T, [(SM, PLAY_STOP, PLAY_STOP.replace("ctx.music->stop();", "return;"))]),
    "play-list-none-no-stop": (SM_T, [(SM, LIST_STOP, LIST_STOP.replace("ctx.music->stop();", "return;"))]),
    "armory-mid-battle-silent": (ARMORY_T, [(ARMORY, ARMORY_MID, "    if (!midBattle_) playMusicList(ctx, kArmoryMusic);\n")]),
    "objectives-silent": (BATTLE_T, [(BATTLE, OBJ, "")]),
    "list-not-remembered-on-play": (MP_T, [(MP, REM_PLAY, "    playlist_.clear();\n")]),
    "list-not-remembered-on-stop": (MP_T, [(MP, REM_STOP, "    out_.reset();")]),
    "string-33-space": (PRES_T, [(PRES, STR33, STR33.replace("\\n", " "))]),
}

names = only or list(MUTANTS)
files = sorted({f for n in names for f, _, _ in MUTANTS[n][1]})
originals = {f: (root / f).read_text() for f in files}
build = ["ninja", "-C", str(root / "build"), "cwg2_tests"]
def git(*a): return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True)
log = open(pathlib.Path(__file__).with_name("mutate_s46.log"), "a")
def say(line):
    print(line, flush=True); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), "-#", filt]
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
