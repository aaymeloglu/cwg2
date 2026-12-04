#!/usr/bin/env python3
"""Stage 40 lane B mutation check: each mutant must make its named tests fail.

Run from the lane-B worktree root with a configured `build/` (SDKROOT/CWG2_DATA exported), with
the tree committed (each mutant is restored with `git checkout`):
    python3 re/export/stage40-evidence/mutate_s40b.py > re/export/stage40-evidence/mutate_s40b.log
Each mutant is one exact text replacement. A baseline run (no mutation) must pass and must match
tests first; a Catch2 spec that matches nothing proves nothing.
"""
import pathlib
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path.cwd()
LR = "engine/src/rules/leader_replacement.cpp"
CI = "engine/src/rules/campaign_interlude.cpp"
SPEC = "[stage40]"

MUTANTS = [
    # The heal threshold 61 (004acc40 4acc9a/4accba).
    ("heal threshold 60", CI,
     "constexpr int kHospitalThreshold = 61;", "constexpr int kHospitalThreshold = 60;", SPEC),
    ("heal threshold 62", CI,
     "constexpr int kHospitalThreshold = 61;", "constexpr int kHospitalThreshold = 62;", SPEC),
    ("heal sets no +0x94 for a leader already out", CI,
     "if (leader(i).health < kHospitalThreshold) leader(i).woundedThisBattle = true;", "", SPEC),
    ("heal roll offset 24, not 25", CI,
     "int d = rng_.roll(0, 99) - 25;", "int d = rng_.roll(0, 99) - 24;", SPEC),
    # The promotion gate (004ac990 and the org loop).
    ("promotion at the target rank too", CI,
     "if (target >= leader(L).rankIdx) return false;", "if (target > leader(L).rankIdx) return false;", SPEC),
    ("promotion ignores +0x9c", CI,
     "return orgHasUnit(s_, o) || attached[size_t(L)];", "return orgHasUnit(s_, o);", SPEC),
    ("a scale-2 regiment reads its own unit, not its brigade's", CI,
     "return brigade && orgHasUnit(s_, *brigade);", "return orgHasUnit(s_, o);", SPEC),
    ("the scale-2 regiment line is not suppressed", CI,
     "if (org(o).level == 3 && in_.scenarioLevel == 2) continue;", "if (false) continue;", SPEC),
    ("an out-of-action f18 is promoted", CI,
     "if (leader(L).health <= 0 || leader(L).outOfAction) continue;", "if (leader(L).health <= 0) continue;", SPEC),
    # DEVIATION (#189): deaths and retirements fill a vacated post.
    ("634/637 do not fill a vacated post", CI,
     "(kind == Departure::kRetired && org(o).commanderIdx == i) || vacant;",
     "(kind == Departure::kRetired && org(o).commanderIdx == i);", SPEC),
    ("637 fills whoever commands", CI,
     "(kind == Departure::kRetired && org(o).commanderIdx == i) || vacant;",
     "kind == Departure::kRetired || vacant;", SPEC),
    # The minted flag (00462f90 463072).
    ("the mint sets no +0x98", LR,
     "minted.minted = true;", "minted.minted = false;", SPEC),
    # woundedThisBattle (00462cf0 bands; the 004ab480 cleanup).
    ("00462cf0 sets no +0x94", LR, "        leader.woundedThisBattle = true;\n", "", SPEC),
    ("the interlude leaves +0x94 set", CI,
     "for (LeaderState& l : s_.leaders) l.woundedThisBattle = false;", "", SPEC),
    # The homeOrgId re-derive (the apply's re-resolve). The pool-clear and mint re-derives are
    # equivalent mutants: the apply that follows each re-derives the same values.
    ("the apply does not re-derive +0x84", LR,
     "    if (apply == Apply::kCommanderAndUnit && validUnit(s, unitIdx)) s.units[size_t(unitIdx)].leaderIdx = row;\n"
     "    deriveHomeOrgIds(s);",
     "    if (apply == Apply::kCommanderAndUnit && validUnit(s, unitIdx)) s.units[size_t(unitIdx)].leaderIdx = row;",
     SPEC),
    # 004ad510's f18 fill.
    ("004ad510 overwrites a held f18", LR,
     "if (apply == Apply::kCommanderAndEmptyF18 && org.u18LeaderIdx == kNoIndex)",
     "if (apply == Apply::kCommanderAndEmptyF18)", SPEC),
    ("004ad510 never fills f18", LR,
     "if (apply == Apply::kCommanderAndEmptyF18 && org.u18LeaderIdx == kNoIndex)",
     "if (false)", SPEC),
    # DEVIATION (#197): the pool takes L's id, not his +0x84; and #189's header omission.
    ("004ac790 pushes L's +0x84 (the faithful org-id write)", CI,
     "return addToPool(*o2, leader(L).id);", "return addToPool(*o2, homeId);", SPEC),
    ("004ac790 pushes a leader already in the pool again", CI,
     "            if (std::find(org(*o2).poolIdx.begin(), org(*o2).poolIdx.end(), L) != org(*o2).poolIdx.end()) return;\n",
     "", SPEC),
    ("633 writes the 700 header at a vacated post", CI,
     "            if (!validLeader(s_, C)) continue;\n            header(l.side, kStrReplacementsHeader);",
     "            header(l.side, kStrReplacementsHeader);\n            if (!validLeader(s_, C)) continue;", SPEC),
    # DEVIATION (#201): the returning f18 takes his post back when T is no org's f18, or the post is vacant.
    ("004ac790's not-found branch leaves T in command (the faithful #201)", CI,
     "            clearHome(T);\n        // DEVIATION (#201)", "            clearHome(T);\n        return;\n        // DEVIATION (#201)", SPEC),
    ("004ac790 leaves a vacated post vacant (the faithful #201)", CI,
     "        if (!validLeader(s_, T)) {\n            org(*o2).commanderIdx = L;\n            return;\n        }",
     "        if (!validLeader(s_, T)) return;", SPEC),
    # The mint's name (00462f90 4630a2..46314d, 0041d5a0).
    ("the mint's uniqueness check ignores the side", LR,
     "return l.side == org.side && l.name == name;", "return l.name == name;", SPEC),
    # 637 retires at health 0; 640 copies 0x27 characters.
    ("637 keeps the leader's health", CI,
     "if (kind == Departure::kRetired) leader(i).health = 0;", "", SPEC),
    ("the rename copies 0x28 characters", CI,
     "constexpr size_t kOrgNameCopy = 0x27;", "constexpr size_t kOrgNameCopy = 0x28;", SPEC),
]


def run(cmd):
    return subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)


def build_and_test(spec, path=None):
    """Returns (verdict, failing test case names). Touches `path` first so a restore never skips a rebuild."""
    if path:
        (ROOT / path).touch()
    b = run(["cmake", "--build", "build", "-j8", "--target", "cwg2_tests"])
    if b.returncode != 0:
        return "BUILD-FAIL", []
    t = run(["./build/cwg2_tests", spec, "-r", "xml"])
    try:
        cases = list(ET.fromstring(t.stdout).iter("TestCase"))
    except ET.ParseError:
        return "CRASH", []  # a mutant that aborts the run is killed, but say so
    if not cases:
        return "NO-TESTS", []
    failed = [tc.get("name") for tc in cases if tc.find("OverallResult").get("success") != "true"]
    return ("PASS" if t.returncode == 0 else "FAIL"), failed


def main():
    base, _ = build_and_test(SPEC)
    print(f"baseline (no mutation), '{SPEC}': {base}")
    if base != "PASS":
        print("baseline is not green (or matched no tests); stopping")
        return 1
    killed = 0
    for name, path, old, new, spec in MUTANTS:
        p = ROOT / path
        text = p.read_text()
        if text.count(old) != 1:
            print(f"SKIP      {name}: anchor found {text.count(old)} times in {path}")
            continue
        p.write_text(text.replace(old, new))
        try:
            result, cases = build_and_test(spec, path)
        finally:
            run(["git", "checkout", "--", path])
            (ROOT / path).touch()
        verdict = {"FAIL": "KILLED", "CRASH": "KILLED", "PASS": "SURVIVED"}.get(result, result)
        killed += verdict == "KILLED"
        print(f"{verdict:9} {name}  [{path}; tests '{spec}']" + ("  (crashed)" if result == "CRASH" else ""))
        for c in cases:
            print(f"            failed: {c}")
    print(f"{killed}/{len(MUTANTS)} killed")
    final, _ = build_and_test(SPEC)  # leave the tree built clean, and green
    print(f"after restore, '{SPEC}': {final}")
    return 0 if killed == len(MUTANTS) else 1


if __name__ == "__main__":
    sys.exit(main())
