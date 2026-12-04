#!/usr/bin/env python3
"""Stage 39 lane B mutation check: each mutant must make its named tests fail.

Run from the worktree root with a configured `build/` (SDKROOT/CWG2_DATA exported):
    python3 re/export/stage39-evidence/mutate_lane_b.py > re/export/stage39-evidence/mutate_lane_b.log
Each mutant is one exact text replacement; the file is restored with `git checkout` after it.
A baseline run (no mutation) must pass first.
"""
import pathlib
import subprocess
import xml.etree.ElementTree as ET
import sys

ROOT = pathlib.Path.cwd()
BS = "engine/src/shell/screens/battle_screen.cpp"
RS = "engine/src/shell/screens/report_screen.cpp"
SM = "engine/src/shell/screen_manager.cpp"
BR = "engine/src/shell/screens/briefing_screen.cpp"
CR = "engine/src/rules/campaign_run.cpp"

MUTANTS = [
    ("651 gate off: a campaign end skips the prompt", BS,
     "    if (ctx.campaign) {\n        openConfirmModal(ModalKind::kCampaignSave",
     "    if (false) {\n        openConfirmModal(ModalKind::kCampaignSave",
     "Stage 39 B1:*"),
    ("651 gate on for every battle", BS,
     "    if (ctx.campaign) {\n        openConfirmModal(ModalKind::kCampaignSave",
     "    if (true) {\n        openConfirmModal(ModalKind::kCampaignSave",
     "Stage 39 B1:*"),
    ("record-once guard removed", BS,
     "        if (!campaignRecorded_) {",
     "        if (true) {",
     "Stage 39 B1:*"),
    ("Yes does not wait for the save panel (records before the save)", BS,
     "    if (yes && openSaveAs(ctx, OverlayTransition::kOpenResult)) return;",
     "    if (yes) openSaveAs(ctx, OverlayTransition::kOpenResult);",
     "Stage 39 B1:*"),
    ("second click goes to the main menu in a campaign", BS,
     "        if (c.campaign) {\n            campaignCalls_.advance(c, column);",
     "        if (false) {\n            campaignCalls_.advance(c, column);",
     "Stage 39 B1:*"),
    ("stage 2 keeps the stage-1 art", RS,
     "backdropArtName(inputs_.mode, inputs_.grade, inputs_.side, /*secondStage=*/true)",
     "backdropArtName(inputs_.mode, inputs_.grade, inputs_.side, /*secondStage=*/false)",
     "*Stage 39 B3:*"),
    ("stage 1 draws the report text", RS,
     "    if (!showsReport()) return;",
     "    if (false) return;",
     "*Stage 39 B3:*"),
    ("result music sides swapped", RS,
     "side == 0 ? (win ? 8 : 10) : (win ? 7 : 9);",
     "side == 0 ? (win ? 7 : 10) : (win ? 8 : 9);",
     "*Stage 39 B3:*"),
    ("briefing keeps the select-screen music", SM,
     "            return musicFileForId(2);",
     "            return nullptr;",
     "Stage 39 B4:*"),
    ("a 651 save's restore does not resume at the result screen", BS,
     "ctx.campaign && campaignCalls_.takeResumeAtResult(*ctx.campaign)",
     "ctx.campaign && false",
     "Stage 39: a campaign battle restored*"),
    ("resume ignores the saved end's reason (always a turn-limit grade)", BS,
     "        if (!end.over) end = BattleEndResult{true, BattleEndReason::kTurnLimit, -1};",
     "        end = BattleEndResult{true, BattleEndReason::kTurnLimit, -1};",
     "Stage 39: a campaign battle restored*"),
    ("resume fallback drops the turn-limit reason", BS,
     "BattleEndResult{true, BattleEndReason::kTurnLimit, -1};  // defensive: VP-graded",
     "BattleEndResult{true, BattleEndReason::kOwnEliminated, -1};  // defensive: VP-graded",
     "Stage 39: a resume whose saved state*"),
    ("a turn-limit end through finishEndTurn skips 651", BS,
     "        openEndgameReport(ctx, end, totalTurns);\n        return;\n    }\n    // Stage 8 W1-C",
     "        openResultScreen(ctx);\n        return;\n    }\n    // Stage 8 W1-C",
     "Stage 39: a campaign battle ending at the turn limit*"),
    ("a held key's repeat advances the result screen", RS,
     "e.type == UiEvent::KeyDown && !e.isRepeat &&",
     "e.type == UiEvent::KeyDown &&",
     "Stage 39: a held key*"),
    ("a right click advances the result screen", RS,
     "    if (e.rightButton && inputs_.mode == ReportMode::kEndgame) return;\n",
     "",
     "Stage 39: the result screen advances on a left click*"),
    ("Escape on a campaign briefing goes back", "engine/src/shell/screens/briefing_screen.cpp",
     "            if (ctx.campaign) return;\n",
     "",
     "Stage 39: in a campaign*"),
    # Audit F1: the first campaign briefing (004493b0 / 00449550 / 00449750).
    ("every campaign briefing shows the .CMP's (battleNum gate off)", BR,
     "ctx.campaign->battleNum == 0 &&",
     "ctx.campaign->battleNum >= 0 &&",
     "Stage 39 F1*"),
    ("the Objectives reuse shows the .CMP's", BR,
     "battleNum == 0 && !objectivesReuse",
     "battleNum == 0",
     "Stage 39 F1*"),
    ("the campaign .FTD is looked up in SCENARIO/", BR,
     "c.unionLeaderGfxId, ctx.paths.campaignDir(),",
     "c.unionLeaderGfxId, ctx.paths.scenarioDir(),",
     "Stage 39 F1*"),
    ("battle 1's nameplate keeps the scenario title", BR,
     "return {c.fullName,",
     "return {info.fullName,",
     "Stage 39 F1*"),
    ("the render draws the scenario's portrait, not the shown one", BR,
     "blitLeaderPortrait(fb, confedPortraits_, shown_.rebLeaderGfxId,",
     "blitLeaderPortrait(fb, confedPortraits_, model_.set.info.rebLeaderGfxId,",
     "Stage 39 F1*"),
    # Audit F2: the real save -> load -> resume path.
    ("a 651 save is not flagged as taken at the battle end", BS,
     "sg.campaign->atBattleEnd = endGrade_.has_value();",
     "sg.campaign->atBattleEnd = false;",
     "Stage 39: a 651 save loads*"),
    ("the load does not arm the resume", CR,
     "run.resumeAtResult = saved.atBattleEnd;",
     "run.resumeAtResult = false;",
     "Stage 39: a 651 save loads*"),
    ("taking the resume flag leaves it armed", BS,
     "                run.resumeAtResult = false;\n",
     "",
     "Stage 39: a 651 save loads*"),
    ("the resume regrades every end as a turn-limit end", BS,
     "BattleEndResult end = TurnController::checkBattleEnd(model_.state, totalTurns);\n        if (!end.over)",
     "BattleEndResult end{};\n        if (!end.over)",
     "Stage 39: a 651 save loads*"),
]


def run(cmd):
    return subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)


def build_and_test(pattern, path=None):
    """Returns (verdict, failing test case names). Touches `path` first so a restore never skips a rebuild."""
    if path:
        (ROOT / path).touch()
    b = run(["cmake", "--build", "build", "-j10", "--target", "cwg2_tests"])
    if b.returncode != 0:
        return "BUILD-FAIL", []
    t = run(["./build/cwg2_tests", pattern, "-r", "xml"])
    cases = list(ET.fromstring(t.stdout).iter("TestCase"))
    if not cases:
        return "NO-TESTS", []  # a pattern that matches nothing proves nothing (commas split Catch2 specs)
    failed = [tc.get("name") for tc in cases if tc.find("OverallResult").get("success") != "true"]
    return ("PASS" if t.returncode == 0 else "FAIL"), failed


def main():
    base, _ = build_and_test("*Stage 39*")
    print(f"baseline (no mutation), '*Stage 39*': {base}")
    if base != "PASS":
        print("baseline is not green; stopping")
        return 1
    killed = 0
    for name, path, old, new, pattern in MUTANTS:
        p = ROOT / path
        text = p.read_text()
        if text.count(old) != 1:
            print(f"SKIP  {name}: anchor found {text.count(old)} times in {path}")
            continue
        p.write_text(text.replace(old, new))
        try:
            result, cases = build_and_test(pattern, path)
        finally:
            run(["git", "checkout", "--", path])
            (ROOT / path).touch()
        verdict = {"FAIL": "KILLED", "PASS": "SURVIVED"}.get(result, result)
        killed += verdict == "KILLED"
        print(f"{verdict:9} {name}  [{path}; tests '{pattern}']")
        for c in cases:
            print(f"            failed: {c}")
    print(f"{killed}/{len(MUTANTS)} killed")
    final, _ = build_and_test("*Stage 39*")  # leave the tree built clean, and green
    print(f"after restore, '*Stage 39*': {final}")
    return 0 if killed == len(MUTANTS) else 1


if __name__ == "__main__":
    sys.exit(main())
