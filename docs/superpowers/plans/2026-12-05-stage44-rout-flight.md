# Stage 44: the rout flight and surrender, `00497760` (#45)

Scope agreed with Andy on 2026-12-05: #45, the full port. That covers `00497760` at all eight call sites (the
six wrapper defender sites, `00498990`'s attacker site and the half-start sweep `00497f60`), with the flee
movement it needs.

Pins:
- `re/export/stage44-evidence/pins-rout-body.md` ("BODY"): the body, its exits, notices and callers;
- `re/export/stage44-evidence/pins-rout-target.md` ("TARGET"): the flee target, the stop hex and the move.

## Rulings (Andy, 2026-12-05)

1. **Scope: the full port.** It includes the seven in-attack sites, and the flee movement as TARGET's
   option (b): the Flee step cost and the flee flood, then a walk with the executor's step rules. Amended in lane
   A's review (coordinator, 2026-12-05): the walk does the executor's own budget-F re-search (TARGET option (c)),
   so there is no port bound on the path.
2. **DEVIATION #224: the in-attack early delete is deferred to the attack's tail** (BODY Q1).
   - The notice, the lift, outcome 5 and the weapon-cost capture (`497829`) happen in place.
   - The roster removal joins the attack's other tail removals (`removalsPendingThisAttack`), so no other unit's
     index changes mid-attack.
   - At half start (`[0x4f2794]` = 0) the delete is immediate, as in the original. The sweep's #84 skip of the
     next record stays.
3. **DEVIATION #225: the cheapest supply train** (TARGET Q1).
   - `00498810` scores each supply hex on its own, or its first admitting neighbour when the hex itself refuses.
   - The strictly cheapest reachable one wins; ties keep the scan's first.
4. **DEVIATION #226: a no-path surrender tallies its own men** (BODY Q2).
   - `497c03` adds the routed unit's men, not roster record `side`'s.
   - It adds them to the same port tally that `00498be0`'s matching write uses today (`losses.eliminated`).
   - The report-row question is #227, out of scope.
5. **A trapped HQ partner (TARGET Q2), coordinator.** Port it faithfully. The partner reads its −1 through
   `BattleState::recordHexId`, as `commandingHqNearInLine` does, so the HQ leg can aim at hex 0000.
6. **Notices (coordinator).** Port 255, 167 and 257 with their titles and audiences recorded in `RoutNotice`.
   Display them ungated, as the port shows every notice today; audience routing is #228. Notice 167's gate
   (`side == [0x4ed15c]`) is part of the rules and is ported: the port's counterpart of `[0x4ed15c]` is the
   human's side, or the current side in hotseat.
7. **RNG.** The body has no rules draws. The march-fatigue pair inside an attack's flight stays #112: mark the
   bound at the walk. Clip and voice picks use the port's existing presentation RNG.
8. **The `0048dee0` lift (coordinator, during lane C).** Deviation 7 (#51) covers only the defender retreat
   check's read of the attacker's hex. After each check, the attacker is lifted for that defender's `00498be0`
   and `00497760`, as the original's whole defender loop runs lifted, so it casts no ZOC on the flight. It is put
   back in roster order before the next check and the relocation. Row 7 says so.
9. **The flight's stat9 refresh (coordinator, from lane B's review).** BODY §4 step 4's selection writes and
   `004b7660` reach the #103 draw-time stat9 store (the chain was walked in bytes by lane C and the audit). The
   flight refreshes stat9 before the walk. Port bound: the Auto-Select option at its default and the fog test
   passing.
10. **Deviation 20 (#191) covers `00497760`'s removals (coordinator).** The early delete and the no-path removal
    delete without a `+0xbc` store, as the trap path does, so they report 0 men to the org like a trapped unit.
    This affects only the between-battle growth ratings; head counts come from each battle's `.UDT`.

## Seam (committed on `stage44-rout` before the lanes branch)

- `BattleUnit::fleeMode` and `fleeTargetHexId` (`rules/battle_state.h`, defaults 0 and 99999). The old
  `fleeing` flag is lane B's to resolve.
- In `rules/movement.h`: `FleeReach`, `floodFleeRange`, `fleeStepCost`, `fleePath` and `walkFleePath`, to be
  implemented by lane A.
- In `rules/rout_flight.h`: `kNoFleeTarget` and `RoutNotice`.
- `AttackResult::routNotices` (`rules/combat.h`) and `RoutedRallyResult::routNotices` (`rules/orders.h`):
  lane C fills them; lane B displays them.

## Lane A: flee movement

Files: `rules/movement_cost.cpp`, `rules/movement_flow.cpp`, `rules/movement.cpp`, `rules/movement.h` (the
seam's bodies and any internal helpers), and a new `tests/flee_movement_test.cpp`.

- **A0. The tie order.** Pin `0045e340`'s insertion walk in bytes (TARGET §4, "a byte check is owed"). Write it
  as an addendum to TARGET.
- **A1. `fleeStepCost`:** `00414e30(U, D, S, 0)`'s Flee arm (TARGET §4).
  - Legality is the Move column in 1..19 plus the coast ladder (`arrivalTerrainAdmits`), then the Flee seed.
  - The road override sets Contig, restoring the seed if it is < 1.
  - A ZOC-to-ZOC step, or an enemy destination, zeroes Flee.
  - Flee has no climb and no negative clamp. Also return the Attack entry.
  - Reuse `terrainEffectSum(…, &TerrFxRow::flee)`, the road probe and `isZocHex`.
- **A2. `floodFleeRange`:** `0045e520(unit, 0, budget, 0, 1)` with `0045e900`'s flee rules.
  - The budget is 1000, or −1 meaning UNITTYPE full MP.
  - Routed units are allowed, and enemy hexes are refused.
  - Occupancy 2 is refused; naval exclusivity applies; both hexes must pass `originalHexOnMap`.
  - While `g_AttackInProgress` is set, a step into either combat hex costs 99999 (`45e7c0..45e7d9`).
  - The ZOC operand is savedMP − raw cost so far.
  - No port-only stack-pair transit rule and no 1 → 0 collapse in the search.
  - Equal costs leave in insertion order (A0). Share the Dijkstra core with `floodFillMoveRange` only if that
    leaves ordinary moves byte-identical; #231 owns their tie order.
  - Name the port's counterpart of `g_AttackInProgress` and of the two combat hexes. If the flood needs them
    passed in, extend the seam signature and tell the coordinator.
- **A3. `fleePath`:** the predecessor walk of `0045d650`, sharing `computeMovePath`'s walk where it can.
- **A4. `walkFleePath`:** `0045c1e0(unit, stop, 0, useFlee=1, 0)` (TARGET §4, "The move" and "Step loop").
  - Its own flood, `0045d600` → `0045d5d0(unit, 0, −1, 0, 1)`: budget UNITTYPE MP, the stored (flight) MP as the ZOC
    operand, the attack's combat hexes excluded; the path to the stop from it (ruling 1 as amended). No path
    (n ≤ 1, `45c37f` → `45cb36`) means no step, then the stat9 tail.
  - Per step:
    - the cost is the Flee entry;
    - when both hexes are ZOC and MP < full, the cost is 0;
    - a cost of 0 is skipped, not a stop: the loop goes on to the next pair with the unit left behind
      (45c5ab → 45c975 → 45ca62 → 45ca8a; corrected by lane A, ruled faithful). On the executor's own path it
      cannot occur, but it stays the loop's rule; MP − cost < 0 stops;
    - otherwise debit the MP, collapsing 1 → 0.
  - Per step, as `executeMovePath` does: the owner write, the 'N' sync and the org capture. Pin from
    `raw-45c1e0.txt` whether a flee step captures VP (the modal 0x76 path), and the stat9 tail store.
  - No undo, no `dugIn` clear, no `movedThisHalf`, and no board-exit offer.
  - March fatigue inside an attack is #112: mark the bound.
  - Reuse `executeMovePath`'s per-step pieces by extracting them, rather than copying.
- **Tests:**
  - a Flee row that differs from Move;
  - the road override;
  - the enemy refusal;
  - the combat-hex exclusion in an attack;
  - an insertion-order tie that picks a different path from (cost, hexId);
  - TARGET's worked stop-short example (MP 9, costs 2,2,2,2,1 ends on hex 4);
  - a ZOC-to-ZOC stop.
- **Mutation script:** Move for Flee, a dropped combat-hex exclusion, a (cost, hexId) tie, a dropped 1 → 0, and a
  dropped ZOC stop.

## Lane B: flee state, save and presentation

Files: `rules/battle_state.cpp`, `gamedata/roster.*`, `shell/save_file.cpp`, `docs/formats/sav.md`, `shell/screens/battle_screen*.{h,cpp}`, and their tests.

- **B1. The build.** Read `.UDT` f30 into `fleeMode` (clamped to 0..2, else 0) and f34 into `fleeTargetHexId` (kept
  if 0..9999, else 99999), as `00405ff0` does (TARGET headline 1).
  - Test it on `SAVEGAME/TUTOR2.UDT` row 23: mode 2, target 1923.
- **B2. The save.** Persist both fields in the port's save, and document them in `sav.md`. Old saves default
  to (0, 99999).
- **B3. `fleeing`.** Find what the voice choice in `battle_screen_input.cpp` stands for: the original's rout voice
  is the executor's action 2, `45c3f3`, for a flee move. Retire `fleeing` if nothing real backs it.
- **B4. Notices.** Display `AttackResult::routNotices` in the attack's modal queue, in order with the attack's other
  notices, and display `RoutedRallyResult::routNotices` on the half-start path.
  - Titles are 382 and 383; bodies are 255, 167 and 257 from the string table.
  - Display is ungated (ruling 6), but the audience is recorded for #228.
- **B5. Flight presentation.** Find what the port already plays for an in-attack rout: clip action 3 (`00403650`),
  the rout voice, and the camera (`004b7660`). Add only what is missing, driven from `AttackResult`. Present a
  half-start flight's move as the port presents other automatic moves.
- **Tests:** a render or modal test for each notice, the save round trip, and the TUTOR2 load.

## Lane C: the body and its call sites

Files: `rules/rout_flight.{h,cpp}` (the seam header plus the new body), `rules/retreat.{h,cpp}`,
`rules/melee_resolution.cpp`, `rules/attack_steps.cpp`, `rules/combat.cpp`, `rules/orders.{h,cpp}`, the
QUALITY-LEDGER, `re/notes/deviations.md`, and tests (a new `tests/rout_flight_test.cpp`, plus the tests BODY
§9 lists).

C1 and C2 need only a `FleeReach`, so they can be tested on hand-built reach tables before lane A lands. Merge
`stage44-rout` once A is merged, then do C3 to C6.

- **C1. The targets** (TARGET §1–§2):
  - `00497eb0`;
  - `00498650`;
  - `00498710`;
  - `00498810` under #225 (ruling 3), with a DEVIATION comment;
  - the adjacency of `004748a0`, including its −1 case;
  - the trapped partner's −1 (ruling 5).
- **C2. The stop hex:** `00498000(unit, path, n, flee=1)` (TARGET §3), on `fleeStepCost`.
  - It walks with the flight MP and no 1 → 0 collapse, then steps back until `admitsUnit(…, fleeFlag = true)`.
  - Keep it shareable with flee 0 for #230.
- **C3. The body:** `00497760(unit, mode)` (BODY §1–§4) with its three exits.
  - **The early delete:** notice 255; lift; outcome 5; `captureWeaponCost(kEighthMen)` on the men before the zero
    (deviation 20 / #191); the removal (immediate at half start, deferred in an attack, ruling 2).
  - **The no-path removal** (half start only): notice 167 behind its gate; supply zeroed; the tally (#226); the
    `497c21` captures behind `friendlyFire`'s half-start constant 0; the lift; outcome 5.
  - **The flight:**
    - the MP is `round(UNITTYPE full MP × 0.6667)`;
    - the stop hex, then `walkFleePath`;
    - clear `attackedFromDir`;
    - in an attack, zero the supply and capture it into `mode`'s Supply cell (`497dad`, ungated);
    - the mode 1 → 2 tail;
    - notice 257.
  - Mode re-picks per BODY §1 C–E.
- **C4. The in-attack sites.**
  - **The six wrapper defender sites:** run per slot, in slot order, before the next slot's `00498be0`, inside
    the lifted window and before the relocation (BODY §7). They replace `surrenderRoutedSupply` at the found-branch
    stand-in.
  - **The attacker site `498bc6`:** replaces `relocateBrokenAttacker`'s slot-2 stand-in (supply and
    `attackedFromDir`), including `0048dee0`'s seeded tail (Stage 43 ruling 6).
  - Retire `surrenderRoutedSupply`. Carry each flight's supply credit into `AttackResult::supplyCaptured[mode]`
    as Stage 43 did.
  - Note in S15-B3 how a fled defender changes the return round.
- **C5. The sweep.** `sweepRoutedUnitsForRally` calls the body with mode 0 for a failed rally (BODY §8).
  - Both removals delete the unit and skip the next record (#84), and the side-emptied test (#83) still holds.
  - A rally success, and `commitManualRally`, zero `fleeMode` (`44c904`) and keep the target.
  - Retire the `resolveRetreatOrDestroy` stand-in, then close ledger S15-B5 and update S15-B12.
- **C6. Notes and deviations.**
  - Add rows for #224, #225 and #226 to `re/notes/deviations.md`, with DEVIATION comments at each site.
  - Fold TARGET headline 1 into `orders.md:233` and `combat.md:1329`.
  - Mark S15-D19's `497832` and `497fd5` as mapped.
- **Tests:**
  - each exit at half start and in an attack;
  - the deferred delete leaves other indices intact (#224);
  - the latch case picks the cheapest train (#225);
  - the tally uses the unit's own men (#226);
  - the mode 1 → 2 tail;
  - the HQ-partner −1;
  - the per-slot order (a fled D0 frees a hex for D1);
  - the supply credit's column;
  - update every test BODY §9 lists.
- **Mutation script:**
  - the mode not cleared on rally;
  - an immediate in-attack delete;
  - the latch restored;
  - the tally on roster `side`;
  - the flight MP at full;
  - the supply credited outside an attack;
  - the early-delete test skipped.

## Order

Lanes A and B run in parallel, and C starts with C1–C2. Merge A and then B; C merges A before C3.

After all three lanes:
1. the full suite;
2. the headless sweep. The numbers will move, because routed units now leave the field. Record the difference
   from `headless_sweep_s43.log`;
3. the whole-stage audit;
4. CI's annotation checks;
5. the PR, after asking Andy.
