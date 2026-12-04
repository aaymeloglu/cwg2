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
     'return side == 0 ? "DIXIE.WAV" : "BATLHYMN.WAV";',
     'return side == 0 ? "BATLHYMN.WAV" : "DIXIE.WAV";',
     "*Stage 39 B3:*"),
    ("briefing keeps the select-screen music", SM,
     '            return "BATCRY_F.WAV";',
     '            return nullptr;',
     "Stage 39 B4:*"),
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
    failed = [tc.get("name") for tc in ET.fromstring(t.stdout).iter("TestCase")
              if tc.find("OverallResult").get("success") != "true"]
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
        verdict = "KILLED" if result == "FAIL" else ("BUILD-FAIL" if result == "BUILD-FAIL" else "SURVIVED")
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
