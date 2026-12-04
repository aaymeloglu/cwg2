"""Mutation check for Stage 38 lane C: #76, the move path's dropped VP award and the board exit
(0045c1e0's offer test 45c960..45c9d1, modal 0x76, the 'E' handler 0044cfa0). Each mutant must fail a
[stage38-c] test.
Usage: mutate_s38_c.py <worktree root> [mutant-name ...]   (no names: every mutant)
Results append to mutate_s38_c.log.
The lane review removed the ZOC refusal (pins-vp §6.1 corrected): zoc-refuses replaces no-zoc-stop and
zoc-last-step-only, which tested it. The first run's move-awards-vp gated the award on ownerAt(stepHex) != side after the owner write, so it
never fired (an equivalent mutant); it now awards on every step."""
import datetime, os, pathlib, re, subprocess, sys

root = pathlib.Path(sys.argv[1]).resolve()
only = sys.argv[2:]
EXIT = "engine/src/rules/board_exit.cpp"
FLOW = "engine/src/rules/movement_flow.cpp"
STATE = "engine/src/rules/battle_state.cpp"
INPUT = "engine/src/shell/screens/battle_screen_input.cpp"
SCREEN = "engine/src/shell/screens/battle_screen.cpp"
HUD = "engine/src/shell/screens/battle_hud.cpp"

DEST_TEST = "    if (unit.hexId != dest) return std::nullopt;\n"
GATES = "    if (value == 0 || !hex || !isSupplyHex(*hex, unit.side) || unit.outcomeCode != kOutcomeActive)"
LIVE = "    const int value = state.vpValueAt(tables.map, dest, unit.side);"
AWARD = "    awardVp(state, side, result.vp);\n"
UNDO = "    if (undo) undo->clear();\n"
MEN = "    unit.men = 0;\n"
REMOVED = " || u.outcomeCode == kOutcomeExited;"
NO_AWARD = "        // No VP award here (#76): the original's move path writes the owner only. Held-hex VP\n"
AI_GATE = "    if (!model_.state.aiControlled[size_t(model_.state.currentSide)]) {\n        if (const std::optional<int> value = boardExitOffer("
VOICE = "/*voice=*/!pendingBoardExit_"
SIDE_END = "    if (exited->sideEliminated)\n"
N_SYNC = "        if (state.ownerAt(stepHex) != unit.side && (state.vpValueAt(map, stepHex, 0) & 0x7fffffff) != 0)\n"
N_CLEAR = "        if (submitsN) undo->clear();  // the 'N' sync committed the move (above)\n"
RESUPPLY_SKIP = "        if (state.removedFromRoster(unit)) continue;  // the original's roster no longer holds the record\n"
LADDER_SKIP = " || state.removedFromRoster(unit)) continue;  // as endTurnBulkResupply"
ORDERS = "engine/src/rules/orders.cpp"
HUD_SKIP = "        if (model.state.removedFromRoster(bu)) continue;\n"
AUTOSELECT = "                if (model_.state.removedFromRoster(bu)) continue;  // deleted from the original's roster\n"

F = "[stage38-c]"
MUTANTS = {
    "zoc-refuses": (F, [(EXIT, DEST_TEST, DEST_TEST + "    if (isZocHex(state, unit.side, dest, tables.unitTypes, tables.map)) return std::nullopt;\n")]),
    "no-destination-test": (F, [(EXIT, DEST_TEST, "")]),
    "value-positive-only": (F, [(EXIT, GATES, GATES.replace("value == 0", "value <= 0"))]),
    "no-supply-gate": (F, [(EXIT, GATES, GATES.replace(" || !isSupplyHex(*hex, unit.side)", ""))]),
    "supply-other-side": (F, [(EXIT, GATES, GATES.replace("isSupplyHex(*hex, unit.side)", "isSupplyHex(*hex, 1 - unit.side)"))]),
    "no-outcome-gate": (F, [(EXIT, GATES, GATES.replace(" || unit.outcomeCode != kOutcomeActive", ""))]),
    "map-value-not-live": (F, [(EXIT, LIVE, "    const int value = hexAt(tables.map, dest) ? vpValueOf(*hexAt(tables.map, dest), unit.side) : 0;")]),
    "exit-adds-pts-from-vps": (F, [(EXIT, AWARD, AWARD + "    state.vpFromHexes[size_t(side)] += result.vp;\n")]),
    "exit-no-award": (F, [(EXIT, AWARD, "")]),
    "exit-keeps-undo": (F, [(EXIT, UNDO, "")]),
    "exit-keeps-men": (F, [(EXIT, MEN, "")]),
    "removed-ignores-exited": (F, [(STATE, REMOVED, ";")]),
    "move-awards-vp": (F, [(FLOW, NO_AWARD, "        awardVp(state, unit.side, state.vpValueAt(map, stepHex, unit.side));\n" + NO_AWARD)]),
    "ai-asks": (F, [(INPUT, AI_GATE, AI_GATE.replace("!model_.state.aiControlled[size_t(model_.state.currentSide)]", "true"))]),
    "voice-not-held": (F, [(INPUT, VOICE, "/*voice=*/true")]),
    "no-side-empty-end": (F, [(SCREEN, SIDE_END, "    if (false)\n")]),
    "minimap-draws-exited": (F, [(HUD, HUD_SKIP, "")]),
    "n-sync-never": (F, [(FLOW, N_CLEAR, "")]),
    "n-sync-mover-slot": (F, [(FLOW, N_SYNC, N_SYNC.replace("vpValueAt(map, stepHex, 0)", "vpValueAt(map, stepHex, unit.side)"))]),
    "n-sync-ignores-owner": (F, [(FLOW, N_SYNC, N_SYNC.replace("state.ownerAt(stepHex) != unit.side && ", ""))]),
    "resupply-exited": (F, [(ORDERS, RESUPPLY_SKIP, "")]),
    "ladder-counts-exited": (F, [(ORDERS, LADDER_SKIP, ") continue;  // as endTurnBulkResupply")]),
    "autoselect-picks-exited": (F, [(SCREEN, AUTOSELECT, "")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
log = open(pathlib.Path(__file__).with_name("mutate_s38_c.log"), "a")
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
    assert "skipped" not in run.stdout, f"a case skipped under {filt!r}"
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
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
