"""Mutation check for Stage 42 lane B: the money (00494750's weapon arm, 00430da0's tail).
Each mutant must fail a test under its filter.
Usage: mutate_s42b.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a worktree with its own build/. Results append to mutate_s42b.log. Run with CWG2_DATA set: the
corpus case must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

COMBAT = "engine/src/rules/combat.cpp"
RETREAT = "engine/src/rules/retreat.cpp"
TURN = "engine/src/rules/turn.cpp"
BATTLE = "engine/src/shell/screens/battle_screen.cpp"

F = "[stage42]"
CASUALTY = "    captureWeaponCost(state, unitIdx, menKilled, WeaponCapture::kMenLost, weapons);\n"
TRAPPED = ("    captureWeaponCost(state, unitIdx, unit.men, trappedCaptureMode(targetHex, attackFromHex, wrapperRolls != nullptr),\n"
           "                      t.weapons);  // on the men before the zero below\n")
ZERO = "    unit.men = 0;\n"
ADJ = "    return directionToward(targetHex, attackFromHex) ? WeaponCapture::kHalfMen : WeaponCapture::kEighthMen;\n"
FAV = "    constexpr double kEarlyFinishFavouredScale = 1.25;  // [0x4ea100]\n"
OTH = "    constexpr double kEarlyFinishOtherScale = 0.75;     // [0x4ea108]\n"
POOL = "    money[0] += state.supplyPool[0];  // [0x4ec194]\n    money[1] += state.supplyPool[1];  // [0x4ec198]\n"
SETTLE = ("    if (!capturedWeaponsSettled_) {\n        capturedWeaponsSettled_ = true;\n"
          "        settleCapturedWeapons(model_.state, model_.playerSide, endTotalTurns_, endEarlyFinish_);\n    }\n")
REPORT_IN = "    ReportInputs in = buildReportInputs(ReportMode::kEndgame, endTotalTurns_);\n"
MUTANTS = {
    # the four sites (497829 is not carried: no port counterpart)
    "casualty-site-dropped": (F, [(COMBAT, CASUALTY, "")]),                                        # 462b3a
    "wrapper-site-dropped": (F, [(RETREAT, TRAPPED, "    if (!wrapperRolls)\n" + TRAPPED)]),      # 498dc8
    "standin-site-dropped": (F, [(RETREAT, TRAPPED, "    if (wrapperRolls)\n" + TRAPPED)]),       # 497c21
    # the men before removal, not after the port's zero
    "men-after-removal": (F, [(RETREAT, TRAPPED + ZERO, ZERO + TRAPPED)]),
    # 498d0a: the surrender (mode 2) vs destroy (mode 3) split on 004748a0
    "wrapper-mode-ignores-adjacency": (F, [(RETREAT, ADJ, "    (void)targetHex; (void)attackFromHex;\n    return WeaponCapture::kEighthMen;\n")]),
    # 49476a: the victim's enemy is credited
    "capturer-is-victim": (F, [(COMBAT, "[victim.side == 0 ? 1 : 0]", "[size_t(victim.side)]")]),
    # 00430da0's tail
    "scale-factors-swapped": (F, [(TURN, FAV, FAV.replace("1.25", "0.75")), (TURN, OTH, OTH.replace("0.75", "1.25"))]),
    "pool-add-dropped": (F, [(TURN, POOL, "")]),
    "settle-once-guard-removed": (F, [(BATTLE, "    if (!capturedWeaponsSettled_) {\n", "    if (true) {\n")]),
    "settle-loses-early-finish": (F, [(BATTLE, "    endEarlyFinish_ = ef;\n", "")]),
    # the settle precedes the report's inputs (004306e0 paints the settled pair)
    "settle-after-report-inputs": (F, [(BATTLE, SETTLE, ""),
                                       (BATTLE, REPORT_IN, REPORT_IN + SETTLE)]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s42b.log"), "a")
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane B)")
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
