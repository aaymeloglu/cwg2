"""Mutation check for #48: 00462cf0's 0x67 question and 0x78 notices (the owner gate, the bands, the
+0x90 / +0x94 writes, the text select, the held order and its probe). Each mutant must fail a test.
#457 adds 00475450's move-time 0x67 (filter F457).
Usage: mutate_leader48.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_leader48.log.
Pattern: re/export/stage45-evidence/mutate_s45.py."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

LR = "engine/src/rules/leader_replacement.cpp"
PRES = "engine/src/rules/presentation.h"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"
ATTACK = "engine/src/shell/screens/battle_screen_attack.cpp"
DRIVER = "engine/src/shell/screens/ai_turn_driver.cpp"

F = "[leader48],[notice228]"

GATE = "    if (band == LeaderHealthBand::kMortallyWounded && validSide(unit.side) && !state.aiControlled[size_t(unit.side)]) {\n"
FORCED = "    if (health <= 40) return LeaderHealthBand::kForcedReplacement;  // <=0 dead or 1-40 badly wounded\n"
ASKED = "    if (health <= 60) return LeaderHealthBand::kMortallyWounded;\n"
X90 = "    if (replace) {\n        if (leader.health > 0) leader.outOfAction = true;\n"
X94 = "    leader.woundedThisBattle = true;\n    bool replace = true;\n"
ACTING = "    const bool acting = side == currentSide;\n"
NOTICES = "    queueLeaderNotices(result.leaderCasualties, leaderEventsPresented, result.leaderCasualties.size());\n    queueAttackRetreats(result);\n"
FILTER = "        if (leaderHealthBand(e.health) != LeaderHealthBand::kForcedReplacement) continue;\n"
PROBE = "    if (!(model_.state.aiControlled[0] && model_.state.aiControlled[1])) {\n"
PROBE_RNG = "{unitTypes_, weapons_, probeMap, tileInfo_, terrFx_, transFx_}, probeRng,\n"
PRESENTED = "    leaderEventsPresented_ = asked + 1;\n"
WALK_GATE = "    if (moveAnim_ && (moveAnim_->fleeing || moveAnim_->followingAttack || input_.pendingBoardExit() ||\n                      input_.pendingLeaderQuestion()))\n"
WALK_END = "            } else if (input_.pendingLeaderQuestion()) {\n                presentLeaderQuestion(ctx);\n            }\n"
STEPS = "engine/src/rules/attack_steps.cpp"
CLIP = "    input.attackerLeaderKilled = result.attackerLeaderHit;\n    input.defenderLeaderKilled = result.defenderLeaderHit;\n"
HIT = "        (victimIsAttacker ? result.attackerLeaderHit : result.defenderLeaderHit) = true;\n"
TITLE = "leaderCasualtyText(e.health, e.side, model_.state.currentSide), kNoticeTitleText,\n"
EXIT_Q = "    if (input_.pendingLeaderQuestion()) {\n        if (!yes) input_.clearPendingBoardExit();\n        presentLeaderQuestion(ctx);\n        return;\n    }\n"
WALK_EXIT = "            } else if (input_.pendingBoardExit()) {\n                // A held 0x67"
INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
F457 = "[leader457]"
DUE = "    return validLeader(state, leader) && state.leaders[size_t(leader)].health < 61;"
PICK = "    const int leader = unitLeaderRecordIdx(state, unit, LeaderPick::kAttachedAlways);\n    return validLeader"
ASK = "            moveLeaderQuestionDue(model_.state, unitIdx)) {"
FRIENDLY = "                return moveClick(hexId, /*friendlyHex=*/true);"
ADMIT = "            if (hexId != model_.state.units[size_t(selIdx)].hexId &&\n                admitsAt(model_.state, selIdx, col, row, ruleTables(), /*fleeFlag=*/false))\n"
COMBAT = "engine/src/rules/combat.cpp"
GUN_CLIP = "            if (shot.casualties.leaderRolled) result.counterBatteryShots.back().attackerLeaderKilled = true;"
ROUTE_FINISH = "                    finishMapClick(ctx, input_.resolveMoveLeaderQuestion(yes));"
REPLACE = "    if (yes) selectAndReplaceLeader(model_.state, pending->unitIdx, rng_);\n"
PROCEED = "    return submitMoveClick(pending->hexId, pending->friendlyHex, /*proceed=*/yes);\n"
KIND1 = "    if (friendlyHex) {\n        if (proceed) issueMoveOrder(hexId);\n        return std::nullopt;\n    }\n"
ROUTE = "                if (input_.pendingMoveLeaderQuestion()) {\n"
COUNTER_Q = "    if (probe.counterBatteryFired() && !std::exchange(counterFiredBeforeQuestion_, true)) {\n"
COUNTER_R = "        if (result.counterBatteryFired() && !counterFiredBeforeChoice)\n"
UNSEEN = "    return moveClick(hexId, /*friendlyHex=*/false);\n}\n"
VOICE = "    if (probe.dispatch != CombatDispatch::kRangedMutual && !std::exchange(heldAttackVoiced_, true))\n"
VOICED = "    if (result.dispatch != CombatDispatch::kRangedMutual && !voiced)\n"
VOICE_RESET = "    if (auto refused = heldAttackRefusal(order)) {\n        heldAttackVoiced_ = false;\n"
NOTICE_TIMEOUT = "kNoticeTitleText,\n                    std::nullopt, 30);\n"
UNDO = "engine/src/rules/movement_flow.cpp"
UNDO_LEADER = "    entry.before.leaderIdx = state.units[size_t(entry.unitIdx)].leaderIdx;\n"
WAIT = "    if (screen_.turnModalOpen() || screen_.awaitingAttackQuestion()) return true;\n"

MUTANTS = {
    # 00462cf0 (rules)
    "owner-gate-asks-computer": (F, [(LR, GATE, GATE.replace(" && !state.aiControlled[size_t(unit.side)]", ""))]),
    "owner-gate-never-asks": (F, [(LR, GATE, GATE.replace("band == LeaderHealthBand::kMortallyWounded", "false"))]),
    "band-41-forced": (F, [(LR, FORCED, FORCED.replace("<= 40", "<= 41"))]),
    "band-60-no-effect": (F, [(LR, ASKED, ASKED.replace("<= 60", "<= 59"))]),
    "x90-before-answer": (F, [(LR, X90, "    if (leader.health > 0) leader.outOfAction = true;\n    if (replace) {\n")]),
    "x94-only-on-yes": (F, [(LR, X94, "    bool replace = true;\n"),
                            (LR, "    if (replace) {\n        if (leader.health > 0)",
                             "    if (replace) {\n        leader.woundedThisBattle = true;\n        if (leader.health > 0)")]),
    # The bodies and the notices (shell)
    "text-acting-inverted": (F, [(PRES, ACTING, ACTING.replace("==", "!="))]),
    "notices-dropped": (F, [(BATTLE, NOTICES, "    queueAttackRetreats(result);\n")]),
    "notice-for-asked-band": (F, [(BATTLE, FILTER, FILTER.replace("!= LeaderHealthBand::kForcedReplacement",
                                                                  "== LeaderHealthBand::kNoEffect"))]),
    "presented-events-repeated": (F, [(BATTLE, PRESENTED, "")]),
    # The held order
    "probe-skipped": (F, [(ATTACK, PROBE, "    if (false) {\n")]),
    "probe-on-live-stream": (F, [(ATTACK, PROBE_RNG, PROBE_RNG.replace("probeRng,", "rng_,"))]),
    "walk-gate-open": (F, [(BATTLE, WALK_GATE, WALK_GATE.replace(" ||\n                      input_.pendingLeaderQuestion()", ""))]),
    "walk-end-drops-question": (F, [(BATTLE, WALK_END, "            }\n")]),
    # The leaderkilled clip (48af1c, 48f078 -> 48f084) and the NOTICE title (462d35, 462daf)
    "clip-keys-on-replacement": (F, [(BATTLE, CLIP, CLIP.replace("LeaderHit", "LeaderReplaced"))]),
    "gun-clip-keys-on-replacement": (F, [(COMBAT, GUN_CLIP, GUN_CLIP.replace("leaderRolled", "leaderReplaced"))]),
    "hit-flag-dropped": (F, [(STEPS, HIT, "")]),
    "notice-untitled": (F, [(BATTLE, TITLE, TITLE.replace("kNoticeTitleText", "{}"))]),
    # The board exit offered on the approach of a held order
    "exit-dismiss-skips-question": (F, [(BATTLE, EXIT_Q, "")]),
    "exit-dismiss-no-keeps-offer": (F, [(BATTLE, EXIT_Q, EXIT_Q.replace("        if (!yes) input_.clearPendingBoardExit();\n", ""))]),
    "walk-end-question-before-exit": (F, [(BATTLE, WALK_EXIT, WALK_EXIT.replace(
        "input_.pendingBoardExit()) {", "input_.pendingBoardExit() && !input_.pendingLeaderQuestion()) {"))]),
    # #457: 00475450
    "move-due-at-61": (F457, [(LR, DUE, DUE.replace("< 61", "<= 61"))]),
    "move-due-below-60": (F457, [(LR, DUE, DUE.replace("< 61", "< 60"))]),
    "move-due-own-leader-only": (F457, [(LR, PICK, PICK.replace("unitLeaderRecordIdx(state, unit, LeaderPick::kAttachedAlways)", "unit.leaderIdx"))]),
    "move-never-asks": (F457, [(INPUT, ASK, "            false) {")]),
    "move-kind1-unasked": (F457, [(INPUT, FRIENDLY, FRIENDLY.replace("moveClick(", "submitMoveClick(").replace("true);", "true, true);"))]),
    "move-kind1-asked-before-admit": (F457, [(INPUT, ADMIT, "            if (hexId != model_.state.units[size_t(selIdx)].hexId)\n")]),
    "move-answer-skips-refusals": (F457, [(BATTLE, ROUTE_FINISH, "                    dispatchAttackOutcome(ctx, input_.resolveMoveLeaderQuestion(yes));")]),
    "move-yes-no-replace": (F457, [(INPUT, REPLACE, "")]),
    "move-no-moves-anyway": (F457, [(INPUT, PROCEED, PROCEED.replace("/*proceed=*/yes", "/*proceed=*/true"))]),
    "move-no-skips-fallthrough": (F457, [(INPUT, PROCEED, "    if (!yes) return std::nullopt;\n" + PROCEED)]),
    "move-kind1-falls-through": (F457, [(INPUT, KIND1, "    if (friendlyHex && proceed) {\n        issueMoveOrder(hexId);\n        return std::nullopt;\n    }\n")]),
    "move-answer-misrouted": (F457, [(BATTLE, ROUTE, "                if (false) {\n")]),
    # The gun's answer (490e57..4911c7) plays before the 0x67 question and is not replayed
    "counter-fire-after-question": (F, [(BATTLE, COUNTER_Q, "    if (false) {\n")]),
    "counter-fire-replayed": (F, [(BATTLE, COUNTER_R, "        if (result.counterBatteryFired())\n")]),
    # The audit round: the held melee's voice (0048aba0), the 0x78 auto-Enter (4840c7..4840eb), undo, unseen kind 2
    "voice-after-question": (F, [(ATTACK, VOICE, "    if (false)\n")]),
    "voice-replayed": (F, [(ATTACK, VOICED, VOICED.replace(" && !voiced", ""))]),
    "voice-flag-kept-on-drop": (F, [(ATTACK, VOICE_RESET, "    if (auto refused = heldAttackRefusal(order)) {\n")]),
    "notice-no-timeout": (F, [(BATTLE, NOTICE_TIMEOUT, "kNoticeTitleText);\n")]),
    "undo-restores-leader": (F457, [(UNDO, UNDO_LEADER, "")]),
    "move-unseen-enemy-unasked": (F457, [(INPUT, UNSEEN, "    return occupants.empty() ? moveClick(hexId, false) : submitMoveClick(hexId, false, true);\n}\n")]),
    "ai-does-not-wait": (F, [(DRIVER, WAIT, WAIT.replace("awaitingAttackQuestion", "awaitingArtilleryQuestion"))]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_leader48.log"), "a")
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
