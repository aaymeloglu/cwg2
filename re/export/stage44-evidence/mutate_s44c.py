"""Mutation check for Stage 44 lane C: 00497760's body, its flee target and stop hex, and its call sites (#45).
Each mutant must fail a test under its filter.
Usage: mutate_s44c.py <tree> [mutant-name ...]   (no names: every mutant)
<tree> is a scratch worktree with its own build/ at lane C's tip (lane A is merged into it). Results append to
mutate_s44c.log. Run with CWG2_DATA set: the a2-a5 replay is a corpus case and must not skip."""
import datetime, pathlib, re, subprocess, sys

args = sys.argv[1:]
root = pathlib.Path(args.pop(0)).resolve()
only = args

ROUT = "engine/src/rules/rout_flight.cpp"
ORDERS = "engine/src/rules/orders.cpp"
STEPS = "engine/src/rules/attack_steps.cpp"
MELEE = "engine/src/rules/melee_resolution.cpp"

# The rout cases (stage44), the supply credits (stage43), the found branch and relocation (stage15), the
# rally sweep and manual rally, the a2-a5 replay, and the harness cases, which run combat_invariants.
F = "[stage44],[stage43],[stage15],[oracle-replay],sweepRoutedUnitsForRally*,commitManualRally*,harness*"
EARLY = "    if (fleeTargetReached(unit, unit.hexId, t.map)) {\n        if (!attack"
SCAN = "    int result = kNoFleeTarget;\n    for (int col = 0; col < t.map.info.xsize; ++col) {\n"
ADMIT = """            if (!admitsAt(state, unitIdx, col, row, t, /*fleeFlag=*/false)) {
                for (const auto& [nc, nr] : hexNeighbors(col, row)) {
                    if (admitsAt(state, unitIdx, nc, nr, t, /*fleeFlag=*/false)) {
                        candidate = hexIdOf(nc, nr);
                        break;
                    }
                }
            }
"""
WIN = "            if (cost < best) {\n                best = cost;\n                result = candidate;\n            }\n"
TAIL = "            unit.fleeMode = 1;\n    }\n    // 497e58"
MUTANTS = {
    # 44c904: a rally zeroes +0xe4, in the sweep and in the manual 'Y'
    "sweep-rally-keeps-mode": (F, [(ORDERS, "            state.units[i].fleeMode = 0;  // 44c904;", "            // 44c904;")]),
    "manual-rally-keeps-mode": (F, [(ORDERS, "        unit.fleeMode = 0;\n    }\n    // Rally never",
                                     "    }\n    // Rally never")]),
    # DEVIATION #224: inside an attack the early delete waits for the attack's tail
    "in-attack-delete-not-deferred": (F, [(ROUT, "        if (attack) state.removalsPendingThisAttack.push_back(unitIdx);\n", "")]),
    # 4977b0..4977c4: the early-delete test on entry
    "early-delete-test-skipped": (F, [(ROUT, EARLY, EARLY.replace("fleeTargetReached(unit, unit.hexId, t.map)", "false"))]),
    # 497829: Weapon Cost x trunc(men/8), not /2
    "early-delete-capture-half": (F, [(ROUT, "unit.men, WeaponCapture::kEighthMen", "unit.men, WeaponCapture::kHalfMen")]),
    # DEVIATION #225: the original's (nx, ny) latch restored
    "latch-restored": (F, [(ROUT, SCAN, "    int latched = -1;\n" + SCAN),
                           (ROUT, ADMIT, ADMIT.rstrip("\n") + " else if (latched >= 0) {\n                candidate = latched;\n            }\n"),
                           (ROUT, WIN, WIN.replace("result = candidate;\n            }", "result = candidate;\n                latched = -1;\n            } else {\n                latched = candidate;\n            }"))]),
    "supply-ties-take-last": (F, [(ROUT, WIN, WIN.replace("cost < best", "cost <= best"))]),
    # DEVIATION #226: the unit's own men, not roster record `side`'s
    "tally-on-roster-side": (F, [(ROUT, "state.losses.eliminated[size_t(side)] += unit.men;",
                                  "state.losses.eliminated[size_t(side)] += state.units[size_t(side)].men;")]),
    # 497caf..497cc4: 2/3 of full MP
    "flight-mp-full": (F, [(ROUT, "double(unitFullMp(unit, t.unitTypes)) * kFlightMpFraction", "double(unitFullMp(unit, t.unitTypes))")]),
    # 497d98: the flight's supply goes only inside an attack
    "supply-credited-outside-attack": (F, [(ROUT, "    if (attack) {\n        // 497d98", "    {\n        // 497d98")]),
    # 497b38: the no-path removal is half start only
    "no-path-removal-in-attack": (F, [(ROUT, "decision.pathTarget == kNoFleeTarget && !attack", "decision.pathTarget == kNoFleeTarget")]),
    # 497a1b: block D only for entry mode 0
    "block-d-any-mode": (F, [(ROUT, "    if (unit.fleeMode == 0) {  // D", "    if (unit.fleeMode != 1) {  // D")]),
    # 4978a3..: block C re-picks when the unit stands on a hex its side does not own
    "block-c-owner-dropped": (F, [(ROUT, "         state.ownerAt(unit.hexId) != unit.side || ", "         ")]),
    # 497e1d: mode 1 is restored when the partner is still away and reachable
    "tail-mode1-not-restored": (F, [(ROUT, TAIL, TAIL.replace("fleeMode = 1;", "fleeMode = 2;"))]),
    # ruling 5: the partner's record hex (-1 when trapped earlier), not its live hex
    "tail-partner-live-hex": (F, [(ROUT, "state.recordHexId(*decision.hq)", "decision.hq->hexId")]),
    # 4980fa..49810d: Attack when Flee is 0
    "attack-fallback-dropped": (F, [(ROUT, "return e.flee != 0 ? e.flee : e.attack;", "return e.flee;")]),
    # 497d71: 004946c0 clears the facing history
    "flight-keeps-history": (F, [(ROUT, "    unit.attackedFromDir = {};  // 004946c0 (497d71)\n", "")]),
    # the notices' gates and audience
    "notice-255-ungated": (F, [(ROUT, "if (!attack || side == noticeSide(state)) out.notices", "out.notices")]),
    "notice-167-ungated": (F, [(ROUT, "        if (side == noticeSide(state)) out.notices.push_back({kRoutNoPathId",
                                "        out.notices.push_back({kRoutNoPathId")]),
    "notice-257-audience": (F, [(ROUT, "side == state.currentSide ? 3 : 2", "3")]),
    # the in-attack sites: the record, and the men 00462190 reads at the tail
    # DEVIATION #224: a melee defender early-deleted in exchange 1 sits out exchange 2 (its broke flag)
    "melee-early-delete-not-flagged": (F, [(MELEE, "if (recordRoutFlight(in, result, d, r.morale.flight) && exchange == 1) broke[i] = true;",
                                            "recordRoutFlight(in, result, d, r.morale.flight);")]),
    # ... and an exchange-2 early delete writes no flag (0048c510's 48dd0a tail list keeps the slot)
    "melee-early-delete-flagged-in-exchange-2": (F, [(MELEE, "if (recordRoutFlight(in, result, d, r.morale.flight) && exchange == 1) broke[i] = true;",
                                                      "if (recordRoutFlight(in, result, d, r.morale.flight)) broke[i] = true;")]),
    # decideAfterExchange: the melee attacker's own 00497760 run is recorded
    "melee-attacker-flight-unrecorded": (F, [(MELEE, "        recordRoutFlight(in, result, att, moved.flight);\n", "")]),
    # 497865: the decision flood floods with the attack's hexes too
    "decision-flood-no-attack-hexes": (F, [(ROUT, "floodFleeRange(state, unitIdx, kDecisionFloodBudget, t, attack);",
                                            "floodFleeRange(state, unitIdx, kDecisionFloodBudget, t, std::nullopt);")]),
    # 00498810: only supply hexes on 00475620's map are scanned
    "supply-scan-off-map": (F, [(ROUT, "            if (!originalHexOnMap(t.map, col, row)) continue;\n            const MapHex* hex",
                                 "            const MapHex* hex")]),
    # #84 / #83: the sweep counts an early delete as a delete too
    "sweep-early-delete-not-counted": (F, [(ORDERS, "if (flight.record.exit != RoutExit::kFled) {",
                                            "if (flight.record.exit == RoutExit::kNoPathRemoval) {")]),
    # 0048e740 never lifts its attacker (only 0048dee0 does)
    "lift-every-dispatch": (F, [(STEPS, "const int lifted = result.dispatch == CombatDispatch::kShortNoReturn ? attackerIdx : -1;",
                                 "const int lifted = attackerIdx;")]),
    "site-record-dropped": (F, [(STEPS, "    result.routFlights.push_back(flight->record);\n", "")]),
    "site-men-before-removal-dropped": (F, [(STEPS, "    in.menBeforeRemoval.emplace_back(unitIdx, flight->menBeforeRemoval);\n", "")]),
    # 0048dee0's defenders retreat and flee with the attacker lifted (48e440..48e54c)
    "dee0-attacker-not-lifted": (F, [(STEPS, "const int lifted = result.dispatch == CombatDispatch::kShortNoReturn ? attackerIdx : -1;",
                                      "const int lifted = -1;")]),
    # 497d3d: 004b7660 -> the #103 draw-time store, before the walk
    "flight-stat9-refresh-dropped": (F, [(ROUT, "    refreshUnitMorale(state, unitIdx, t);\n", "")]),
    # 497fb9..497fd5: the sweep counts both removals
    "sweep-no-path-not-destroyed": (F, [(ORDERS, "if (flight.record.exit != RoutExit::kFled) {",
                                         "if (flight.record.exit == RoutExit::kEarlyDelete) {")]),
}
names = only or list(MUTANTS)
unknown = [n for n in names if n not in MUTANTS]
assert not unknown, unknown
build = ["cmake", "--build", str(root / "build"), "--target", "cwg2_tests"]
files = {f for n in names for f, _, _ in MUTANTS[n][1]}
originals = {f: (root / f).read_text() for f in files}
def git(*a):
    return subprocess.run(["git", "-C", str(root), *a], capture_output=True, text=True, errors="replace")
log = open(pathlib.Path(__file__).with_name("mutate_s44c.log"), "a")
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
    say(f"== {datetime.datetime.now():%Y-%m-%d %H:%M} at {head} (lane C)")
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
            failed = sorted(set(re.findall(r"^(/\S+\.(?:cpp|h)):\d+: FAILED", t.stdout, re.M)))
            results[name] = ("killed by " + ", ".join(pathlib.Path(f).name for f in failed)) if t.returncode != 0 else "SURVIVED"
        say(f"{name}: {results[name]}")
finally:
    for f, text in originals.items(): (root / f).write_text(text)
    subprocess.run(build, capture_output=True)
sys.exit(0 if all(v.startswith("killed") for v in results.values()) else 1)
