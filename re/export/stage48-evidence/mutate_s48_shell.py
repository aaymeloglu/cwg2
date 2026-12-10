"""Mutation check for Stage 48 lane A: the Armory and Ctrl-W on g_CampaignSideFlag (#253), the day music
(#159), the #83 half start's handover (#236) and the retreat move's Rout voice (#235). Each mutant must fail a
test under its filter.
Usage: mutate_s48_shell.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s48_shell.log. Run with CWG2_DATA set."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

BATTLE = "engine/src/shell/screens/battle_screen.cpp"
BATTLE_H = "engine/src/shell/screens/battle_screen.h"
MUSIC = "engine/src/shell/music_player.cpp"
STEPS = "engine/src/rules/attack_steps.cpp"
MELEE = "engine/src/rules/melee_resolution.cpp"

SHELL = "[stage48],[stage44],#83*"
RULES = ("resolveAttack: defenderOutcomeKind*,resolveAttack: kRangedMutual credits*,"
         "00462190 reads each unit's men before*")

FLAG = "    int campaignSideFlag() const { return hotseat() ? model_.state.currentSide : model_.playerSide; }\n"
MENU = "        return model_.state.currentSide != campaignSideFlag() || panelClicksRefused();\n"
SIDE = "    in.side = campaignSideFlag();\n"
MONEY = "    in.money = model_.state.losses.weaponCostCaptured[size_t(in.side)];\n"
CTRLW = "            if (!campaignSideMenuRefused()) openArmory(ctx, OverlayTransition::kClose);\n"
LIST = "    const std::vector<std::string> list = battleMusicList(night, campaignSideFlag(), music);\n"
SAME = "    if (sameId)\n"
SAME_ARG = "    playBattleMusic(ctx, model_.night, /*sameId=*/model_.night == nightBefore);\n"
KEEP = ("    rememberPlaylist();\n"
        "    playlist_ = tracks;  // playlistIndex_ and the entry playing stay; advancePlaylist reads the new list\n")
SHARED = "        for (const auto& list : sharedIndexLists_) resumeIndex_[list] = playlistIndex_;\n"
LINK = "    sharedIndexLists_.insert(playlist_);\n" 
SHAPE = "    if (playlist_.empty() || tracks.size() != playlist_.size()) {\n"
HANDOVER = "    if (!sweepEnded || !aiControlsCurrentSide()) modalQueue_.push_back(turnModalMessage_);\n"
LOG = "    if (combatLog_ && !result.battleEnd.over) {"
VOICE = "    for (const int unitIdx : result.retreatMoves) input_.playUnitVoice(unitIdx, SoundFxAction::kRout);\n"
RECORD = "    if (retreat.retreated) result.retreatMoves.push_back(unitIdx);\n"
RANGED_SITE = "        recordDefenderRetreat(result, defenderIdx, morale.retreat);\n"
MELEE_SITE = "                recordDefenderRetreat(result, d, r.morale.retreat);\n"
FLAGS_ONLY = ("result.defenderRetreated = result.defenderRetreated || {r}.retreated; "
              "result.defenderDestroyed = result.defenderDestroyed || {r}.destroyed;\n")

MUTANTS = {
    # #253
    "flag-ignores-hotseat": (SHELL, [(BATTLE_H, FLAG, FLAG.replace("hotseat() ? model_.state.currentSide : ", ""))]),
    "flag-always-current": (SHELL, [(BATTLE_H, FLAG, FLAG.replace("hotseat() ? model_.state.currentSide : model_.playerSide",
                                                                  "model_.state.currentSide"))]),
    "armory-side-picked": (SHELL, [(BATTLE, SIDE, "    in.side = model_.playerSide;\n")]),
    "armory-money-picked": (SHELL, [(BATTLE, MONEY, MONEY.replace("in.side", "model_.playerSide"))]),
    "ctrlw-ai-gate-only": (SHELL, [(BATTLE, CTRLW, CTRLW.replace("campaignSideMenuRefused()", "aiControlsCurrentSide()"))]),
    "menu-gate-no-flag-test": (SHELL, [(BATTLE_H, MENU, "        return panelClicksRefused();\n")]),
    # #159
    "music-keyed-on-picked": (SHELL, [(BATTLE, LIST, LIST.replace("campaignSideFlag()", "model_.playerSide"))]),
    "music-half-restarts": (SHELL, [(BATTLE, SAME, "    if (false)\n")]),
    "music-crossing-continues": (SHELL, [(BATTLE, SAME_ARG, SAME_ARG.replace("model_.night == nightBefore", "true"))]),
    "continue-restarts-index": (SHELL, [(MUSIC, KEEP, "    playlistIndex_ = 0;\n    playlist_ = tracks;\n")]),
    "continue-any-shape": (SHELL, [(MUSIC, SHAPE, "    if (playlist_.empty()) {\n")]),
    "day-index-not-shared": (SHELL, [(MUSIC, SHARED, "        ;\n")]),
    "day-index-left-list-unlinked": (SHELL, [(MUSIC, LINK, "")]),
    # #236
    "handover-dropped-on-sweep-end": (SHELL, [(BATTLE, HANDOVER, HANDOVER.replace(" || !aiControlsCurrentSide()", ""))]),
    "handover-on-ai-sweep-end": (SHELL, [(BATTLE, HANDOVER, "    modalQueue_.push_back(turnModalMessage_);\n")]),
    "sweep-end-skips-half-start": (SHELL, [(BATTLE, LOG, "    if (result.battleEnd.over) {\n"
                                                         "        beginHalfModalSequence(ctx, result);\n"
                                                         "        return;\n    }\n" + LOG)]),
    # #235
    "retreat-voice-dropped": (SHELL, [(BATTLE, VOICE, "")]),
    "retreat-move-unrecorded": (RULES, [(STEPS, RECORD, "")]),
    "retreat-move-on-trapped": (RULES, [(STEPS, RECORD, RECORD.replace("retreat.retreated", "retreat.retreated || retreat.destroyed"))]),
    "ranged-site-no-move": (RULES, [(STEPS, RANGED_SITE, "        " + FLAGS_ONLY.format(r="morale.retreat"))]),
    "melee-site-no-move": (RULES, [(MELEE, MELEE_SITE, "                " + FLAGS_ONLY.format(r="r.morale.retreat"))]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s48_shell.log"), "a")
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
