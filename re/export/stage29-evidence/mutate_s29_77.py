"""Mutation check for Stage 29 lane A (#77): the readers of the static supply flag (.MHX field 18) and the
owner byte, the load seed (field 7, then each placed unit's hex) and the restore rule.
Each mutant must fail a test in its own filter.
Usage: mutate_s29_77.py <worktree root> [mutant-name ...]   (no names: every mutant)
CWG2_DATA must point at the game data, or the corpus case skips. Results append to mutate_s29_77.log."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
AI = "engine/src/rules/ai_planner.cpp"
REND = "engine/src/battle/map_renderer.cpp"
BS = "engine/src/rules/battle_state.cpp"
RESTORE = "engine/src/shell/battle_restore.cpp"

R3 = "            if (!hex || !isSupplyHex(*hex, side) || vpAt(mapCtx, hexId, side) <= 0) continue;\n"
R4 = "    if (!scored || supplyFlagSum(*scored) < 1) {\n"
R5_OWNER = "            if (!hex || !originalHexOnMap(map, col, row) || state.ownerAt(hexId) == u.side) continue;  // 43755c\n"
R5_SUM = "            if (vpAt(mapCtx, hexId, 0) + vpAt(mapCtx, hexId, 1) <= 0 || supplyFlagSum(*hex) > 0) continue;\n"
R1 = "                if (!supply && objective)\n"
SEED7 = "        if (hex.u7 == 0 || hex.u7 == 1) state.vpOwner[hex.hexId] = hex.u7;\n"
CALLS = "    seedOwnersFromMap(st, set.map);\n    stampOccupantOwners(st, set.map);\n"
STAMP = "        if (BattleState::occupiesBoard(unit) && hexAt(map, unit.hexId)) state.vpOwner[unit.hexId] = unit.side;\n"
REST_SEED = "        seedOwnersFromMap(state, scenario.map);\n"
REST_OVERLAY = "        for (const auto& [hex, owner] : saved) state.vpOwner[hex] = owner;\n"
R2_A = "                if (owner == a) sumA += vpValueOf(*hex, a);\n"
R2_B = "                else if (owner == b) sumB += vpValueOf(*hex, b);\n"
R2_RET = "    return sumB == 0 ? 1000.0 : double(sumA) / double(sumB);\n"
R2_CALL = "    const double hexRatio = vpHexRatio(state, side, other, map);\n"
REST_STAMP = "        stampOccupantOwners(state, scenario.map);\n"

FR = "*#77*,scoreFriendlyHex*,hysteresis*,findWeakEnemyObjectiveHexes*,renderUnits: VP flag*,computeObjectiveHex*"
F2 = "*#77 vp_hex_ratio*,Defend(1) forces*,hysteresis*,computeObjectiveHex*"
FS = "*#77*,corpus: buildBattleState over every scenario*"
# name -> (filter, [(file, old, new), ...]); every old must occur exactly once.
MUTANTS = {
    "R3-no-supply-gate": (FR, [(AI, R3, "            if (!hex || vpAt(mapCtx, hexId, side) <= 0) continue;\n")]),
    "R3-no-vp-gate": (FR, [(AI, R3, "            if (!hex || !isSupplyHex(*hex, side)) continue;\n")]),
    "R3-other-side-supply": (FR, [(AI, R3, R3.replace("isSupplyHex(*hex, side)", "isSupplyHex(*hex, 1 - side)"))]),
    "R3-reads-owner": (FR, [(AI, R3, "            if (!hex || state.ownerAt(hexId) != side) continue;\n")]),
    "R4-no-gate": (FR, [(AI, R4, "    if (true) {\n")]),
    "R4-owner-gate": (FR, [(AI, R4, "    if (state.vpOwner.find(hexId) == state.vpOwner.end()) {\n")]),
    "R5-unowned-excluded": (FR, [(AI, R5_OWNER, "            if (!hex || !originalHexOnMap(map, col, row) || state.vpOwner.count(hexId) == 0 || state.ownerAt(hexId) == u.side) continue;  // 43755c\n")]),
    "R5-no-board-test": (FR, [(AI, R5_OWNER, "            if (!hex || state.ownerAt(hexId) == u.side) continue;\n")]),
    "R5-no-supply-gate": (FR, [(AI, R5_SUM, "            if (vpAt(mapCtx, hexId, 0) + vpAt(mapCtx, hexId, 1) <= 0) continue;\n")]),
    "R1-no-supply-gate": (FR, [(REND, R1, "                if (objective)\n")]),
    "R1-no-vp-gate": (FR, [(REND, R1, "                if (!supply)\n")]),
    "seed-no-field7": (FS, [(BS, SEED7, "        (void)hex;\n")]),
    "seed-field7-includes-2": (FS, [(BS, SEED7, "        if (hex.u7 >= 0 && hex.u7 <= 2) state.vpOwner[hex.hexId] = hex.u7;\n")]),
    "seed-no-stamp": (FS, [(BS, STAMP, "        (void)unit, (void)map;\n")]),
    "seed-stamp-before-field7": (FS, [(BS, CALLS, "    stampOccupantOwners(st, set.map);\n    seedOwnersFromMap(st, set.map);\n")]),
    "seed-stamps-pending": (FS, [(BS, STAMP, "        if (hexAt(map, unit.hexId)) state.vpOwner[unit.hexId] = unit.side;\n"
                                              "    for (const BattleUnit& unit : state.pendingReinforcements)\n"
                                              "        if (hexAt(map, unit.hexId)) state.vpOwner[unit.hexId] = unit.side;\n")]),
    "restore-no-baseline": (FS, [(RESTORE, REST_SEED, "")]),
    "restore-baseline-wins": (FS, [(RESTORE, REST_SEED, ""), (RESTORE, REST_OVERLAY, REST_OVERLAY + REST_SEED)]),
    "restore-no-stamp": (FS, [(RESTORE, REST_STAMP, "")]),
    "R2-entry-count": (F2, [(AI, R2_A, "                if (owner == a) sumA += 1;\n"),
                            (AI, R2_B, "                else if (owner == b) sumB += 1;\n")]),
    "R2-other-sides-value": (F2, [(AI, R2_A, "                if (owner == a) sumA += vpValueOf(*hex, b);\n"),
                                  (AI, R2_B, "                else if (owner == b) sumB += vpValueOf(*hex, a);\n")]),
    "R2-unowned-counts-for-b": (F2, [(AI, R2_B, "                else sumB += vpValueOf(*hex, b);\n")]),
    "R2-no-1000": (F2, [(AI, R2_RET, "    return (double(sumA) + 1.0) / (double(sumB) + 1.0);\n")]),
    "R2-zero-sum-is-1": (F2, [(AI, R2_RET, "    return sumB == 0 ? 1.0 : double(sumA) / double(sumB);\n")]),
    "R2-args-swapped": (F2, [(AI, R2_CALL, "    const double hexRatio = vpHexRatio(state, other, side, map);\n")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
assert os.environ.get("CWG2_DATA"), "set CWG2_DATA"
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s29_77.log"), "a")
def say(line):
    print(line); log.write(line + "\n"); log.flush()
def tests(filt):
    return [str(root / "build/cwg2_tests"), filt]
def baseline(filt):
    """The clean tree must pass with a non-empty match, or every 'killed' is vacuous."""
    ls = subprocess.run(tests(filt) + ["--list-tests"], capture_output=True, text=True).stdout
    n = int(re.search(r"(\d+) matching test case", ls).group(1))
    assert n > 0, f"filter {filt!r} matches no tests"
    run = subprocess.run(tests(filt), capture_output=True, text=True)
    assert run.returncode == 0, f"clean tree fails {filt!r}"
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r} (CWG2_DATA?)"
    say(f"baseline {filt}: {n} test cases pass")
say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {subprocess.run(['git', '-C', str(root), 'rev-parse', '--short', 'HEAD'], capture_output=True, text=True).stdout.strip()}")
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
            t = subprocess.run(tests(filt), capture_output=True, text=True)
            failed = sorted(set(re.findall(r"^(/\S+\.cpp):\d+: FAILED", t.stdout, re.M)))
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
