# CWG2 Stage 10 — Movement Fidelity, Combat-Severity VP, Manual Rally: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Movement costs match the original's pinned model (road-following `Contig?`, climb, `.TMD` overlay, `[1,19]` gate, boolean DigIn/Rest), combat severity accrues VP and a per-side morale pool, and a routed unit cannot move until the player rallies it through the original's manual Rally flow.

**Architecture:** Four serial milestones per the spec (`docs/superpowers/specs/2026-09-09-cwg2-stage10-mobility-and-rally-design.md`). M1 extends `rules/movement` (cost model with a FROM hex, the overlay and fold rules inside `terrainEffectSum`) and closes `calcAttackNumber`'s elevation stub. M2 extends `comboMoraleAndVp` with the VP/pool outputs and adds `BattleState::moralePool`. M3 adds one rules gate for routed units, a `rules::applyManualRally` order, and the unit-panel click that drives it. M4 closes out.

**Tech Stack:** C++17, CMake, Catch2 (`ctest`), SDL2 via sdl2-compat (640×480 logical space), Python 3 for the RE gates.

---

## Context primer (read before any task)

- Build: `cmake -B engine/build -S engine && cmake --build engine/build -j`; test: `ctest --test-dir engine/build --output-on-failure` — **plain ctest, no `CWG2_DATA` env var**; ctest is AUTHORITATIVE (discovery-count guard since Stage 8 — never substitute the raw binary). 1120 tests green at branch cut (5bcb13d). Zero-warning build is a gate (the lone pre-existing Release warning in battle_hud.cpp predates the branch). Andy's play binary is the TOP-LEVEL `./build` — rebuild (`cmake --build build -j`) at every milestone close.
- Annotation gates (all four at every commit): `python3 re/scripts/LintAnnotations.py re/annotations`; `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict` (2403/2403); same for `re/functions-promoted.txt`; `python3 -m unittest discover -s re/scripts -p 'test_*.py'` (36, NOT pytest).
- Tests: every assertion is `[INV]` or `[RE file:line]` — NO recorded-output assertions. Mutation-verification per the Stage 8 scoping amendment: MANDATORY for [RE]/[INV] rules-behavior tests and anything silently wrongable (labels, wiring, gating); EXEMPT for by-construction assertions (STATE the exemption). Post-mutation: rerun the affected test files, ONE full suite at commit. Repo-root data readers get the `[corpus]` tag + skip-if-data-absent guard FROM DAY ONE (`corpusDataRoot()` idiom, Stage 9 Task 1).
- Rules-behavior tasks: run `./engine/build/cwg2 --data iso/CWG2DATA --scenario HARDEE1 --grind-unit 2021 --grind-attacks 8 --grind-seed 1` before AND after, eyeball the trajectory, explain every delta; reviews of those tasks include one grind run. A test's band must be justified by genuine variance in its own comment — never to absorb a derivation disagreement.
- Decompiler hazards (house list, all have burned us): FPU-sequence mangling; dropped call args (objdump recovery); bit-tests printed as division; BY-ADDRESS OUT-PARAMS invisible to text greps; functions peeking into the CALLER's frame via hardcoded ESP offsets (`FUN_00414b30`, `FUN_004149e0`, `FUN_00414bc0` all do — Ghidra invents `in_stack_*` names; map them by offset arithmetic: R2 record at frame `+0x8`, the row/mod at `+0x6c`); polarity of "if NOT X { escape } fall through" ladders; **out-of-order emitted stores** (the `FUN_004149e0` Morale line sits after the `+0xcc` line — read every store, never assume order = field order); struct-copy artifacts hiding a side index (`FUN_00462190`'s `iStack_*`).
- Raw PE reads: `gamefiles/WIN95/Cwg2.exe`, image base 0x400000; `.data` VA 0x4eb000 → file offset 0xe9400 (so file = VA − 0x1c00 inside `.data`; `.rdata` VA 0x4ea000 → 0xe8a00). Default terrain record `DAT_004edb10` = file 0xebf10, 25 zero dwords (verified 2026-09-09).
- Oracle: NONE this stage. Read-only rule stands. STOP-and-report beats fabricating; catching an investigator error is success.
- Layering: `cwg2_rules` links PUBLIC `cwg2_gamedata` ONLY. `BattleScreen` stays SDL-free/headless. `shell/` may use rules types.
- Workflow per task: fresh sonnet implementer, TWO-STAGE review (spec reviewer independently re-derives every RE/data claim; then quality review per DRY/simple/reused), polish until APPROVE, commit per task with explicit `git add <paths>`, never `-a`. Every brief: **"never delete files you didn't create; Andy's untracked files are inviolate."** Read-only investigations never queue; provably-disjoint writers may use worktrees (symlink `iso/`+`gamefiles/` in), one integration gate at merge; anything touching `rules/combat.cpp` serializes (Tasks 6, 8, 11).
- Recon reports from the brainstorm (session scratchpad; facts folded into the spec): the movement/#23/#21 report and the #20 report. The spec is the durable source.

## File structure (what Stage 10 creates/modifies)

```
engine/src/gamedata/terrfx.{h,cpp}            MOD T1 (TerrFxRow::contig; named road/rail mask bits)
engine/src/gamedata/map.{h,cpp}               MOD T1 (u6/u11/u14 → elevGrid/roadCode/railCode)
docs/formats/mhx.md, tmd.md                   MOD T1 (field 11/14 pins), T4 (.TMD column semantics)
engine/src/rules/movement.{h,cpp}             MOD T1 (directionToward), T2 (cost model w/ FROM), T4 (overlay),
                                                  T5 (all-rows predicate), T9 (rout gate; delete the deviation)
engine/src/rules/orders.cpp                   MOD T5 (DigIn/Rest gates), T11 (applyManualRally)
engine/src/rules/orders.h                     MOD T11
engine/src/rules/combat.{h,cpp}               MOD T6 (elevation), T8 (VP/pool outputs), T11 (attemptRally reuse)
engine/src/rules/battle_state.h               MOD T8 (moralePool), T9 (outcomeCode comment)
engine/src/rules/ai_planner.cpp               MOD T9 (routed-unit move filter)
engine/src/shell/save_file.{h,cpp}            MOD T8 (moralepool= key, six touch points)
engine/src/shell/screens/battle_screen*.{h,cpp}, battle_hud.{h,cpp}   MOD T12 (unit-panel click → Rally flow)
engine/tests/movement_test.cpp                MOD T1, T2, T4, T5, T9
engine/tests/corpus_battle_test.cpp           MOD T3 (overrides → teeth)
engine/tests/orders_test.cpp                  MOD T5, T11
engine/tests/combat_morale_test.cpp           MOD T6
engine/tests/combat_severity_test.cpp         MOD T8
engine/tests/save_file_test.cpp               MOD T8
engine/tests/ai_planner_test.cpp              MOD T9
engine/tests/attrition_test.cpp               MOD T11
engine/tests/battle_screen_test.cpp           MOD T12
re/notes/orders.md                            MOD T5 (pin corrections), T10 (Rally pin)
re/notes/combat.md                            MOD T6, T7 (pool pin), T8
re/annotations/functions.d/*.tsv, globals.d/* MOD T7, T10 (new pins: FUN_00463aa0, DAT_004ec19c, +0xe4, +0x30)
```

Binding names (cross-task): `TerrFxRow::contig`; `MapHex::elevGrid/roadCode/railCode`; `terrfx.h` constants `kTerrFxRoadBit=0x100, kTerrFxMajorRoadBit=0x200, kTerrFxSunkenRoadBit=0x4000, kTerrFxCityBit=0x2, kTerrFxRailBit=0x400, kTerrFxUnRailBit=0x800`; `std::optional<int> directionToward(int fromHexId, int toHexId)`; `int moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, int fromHexId, int toHexId)`; `roadIdBetween(map, transFx, toHexId, fromHexId)`; `TerrainEffectSum::rows` (resolved row count) + `bool terrainAllRowsNonZero(...)`; `TerrainModContext{int weaponRange}`; `BattleState::moralePool` (`std::array<int,2>`); save key `moralepool=`; `MoraleDelta::{attackerVp, defenderVp, attackerPool, defenderPool}` (T8 quality may re-shape); `rules::applyManualRally` → `ManualRallyResult`; `kRoutedMoveRefusal` string; `BattleHud::panelClicked(e, side)`.

---

## Milestone 1 — Movement fidelity

### Task 1: Data groundwork — `contig`, field names, mask-bit constants, `directionToward`

**Files:** Modify `engine/src/gamedata/terrfx.{h,cpp}`, `engine/src/gamedata/map.{h,cpp}` (+ every `u6`/`u11`/`u14` reader — grep `\.u6\b|\.u11\b|\.u14\b` across `engine/`), `engine/src/rules/movement.{h,cpp}`, `docs/formats/mhx.md`; tests `engine/tests/movement_test.cpp`, `engine/tests/terrfx_test.cpp` (or the existing TERRFX parse test file — locate it).

- [ ] **Step 1: Failing tests.** (a) `[RE TERRFX.TXT:1 header]` TERRFX parse exposes `contig` from column "Contig?" — a hand-written 3-row table with Contig 0/2/888 round-trips into `TerrFxRow::contig`. (b) `[RE orders.md: STATIC PIN step 3 / FUN_00474650]` `directionToward(6938, 6837) == 5` (NW of an even column? — DERIVE from `hexNeighbors(69,38)`: the index whose neighbor is (68,37)), `directionToward(6837, 6938) == 2`, `directionToward(6837, 6738) == 4`, `directionToward(6938, 6931) == nullopt` (not adjacent). (c) `[corpus]` 6837's `roadCode == 2101010`, 6938's `roadCode` side 5 digit > 0, 6738's side 1 digit > 0 (BULL1.MHX, skip-if-absent). Run → FAIL.
- [ ] **Step 2: Implement.** `terrfx.cpp`: `const int contigCol = findColumn(t, "Contig?")`, `row.contig = cellIntAt(...)`. `map.h`: rename `u6→elevGrid` (mhx.md already pins field 6 as elevGrid, Stage 6), `u11→roadCode`, `u14→railCode` with comments citing orders.md STATIC PIN step 3; fix every reader. `terrfx.h`: the six `constexpr uint32_t kTerrFx*Bit` constants with the TRANSFX-name citations. `movement.{h,cpp}`: `std::optional<int> directionToward(int fromHexId, int toHexId)` = the index `d` in 0..5 with `hexNeighbors(col(from), row(from))[d] == (col(to), row(to))`, nullopt otherwise. `mhx.md`: fields 11 and 14 rows become `roadCode`/`railCode` with the 7-digit decoding + the three-hex corpus consistency check from the pin.
- [ ] **Step 3: Green; mutation** — swap the parity table rows → (b) fails; parse "Move" instead of "Contig?" → (a) fails.
- [ ] **Step 4: Full gates; commit** `git add engine/src/gamedata/terrfx.h engine/src/gamedata/terrfx.cpp engine/src/gamedata/map.h engine/src/gamedata/map.cpp engine/src/rules/movement.h engine/src/rules/movement.cpp docs/formats/mhx.md engine/tests/<the test files>` → `feat(gamedata): TerrFxRow::contig, MHX road/rail/elevation field names, directionToward (Stage 10 T1)`.

### Task 2: The cost model — road-following `Contig?`, climb, `[1,19]` gate, MP==1 quirk

**Files:** Modify `engine/src/rules/movement.{h,cpp}` (`moveCost` gains `fromHexId`; `stepCost`, `floodFillMoveRange`, `computeMovePath`, `executeMove` thread it), `engine/src/rules/combat.cpp:1758` (`findRetreatHex`: FROM = the ring's origin hex the candidate is stepped from — read the loop; if the ring walk has no single FROM, use `unit.hexId` for ring 0 and the visited predecessor otherwise, and DOCUMENT the choice with the `0048a490` citation), tests `engine/tests/movement_test.cpp`.

- [ ] **Step 1: Grind BEFORE** (standard HARDEE1) + BULL1 probe: `./engine/build/cwg2 --data iso/CWG2DATA --scenario BULL1 --load-save` is NOT needed — write a tiny `[corpus]` test-side probe printing `legalMoves` size for Radford (id 1013 @6938) at 18 MP; record the number in the task report.
- [ ] **Step 2: Failing tests, all `[RE orders.md: STATIC PIN]`, synthetic fixtures unless marked `[corpus]`:** (a) `[corpus]` road step 6938→6837 costs 2 for Radford (class 5, formation 0; Major Road row's Contig? = 2), not 3; (b) `[corpus]` 6938→6937 costs 3; 6932→6931 costs 6 (Grass 3 + MajorRoad 0 + Tree 3, 6931's road exits N and SW, not S); (c) climb: synthetic two-hex map, to.elevGrid = from.elevGrid + 2 → cost = seed + 2; reverse direction → seed; road step with a climb → Contig + climb; (d) `[1,19]`: a synthetic row with Move 20 → `kBlockedMoveCost`; Move 19 → 19; (e) `[corpus]` with Radford's REAL 18 MP: `computeMovePath(6938→6931)` has 9 hexes (6938,6837,6836,6835,6834,6833,6832,6831,6931) and costs 16 (`legalMoves[6931] == 16`); 6932 (column route) is NOT in `legalMoves`; (f) Contig 0 on a road row → the seed (a synthetic road row with Contig 0, Move 3 → 3); Contig 888 → seed + 2; (g) `MP == 1 → 0` after a step (`state_ExecuteMoveOrder 0045c1e0`): a unit with 4 MP taking a 3-cost step ends at 0, not 1 — FIRST check whether the port already does this (grep `mp == 1` in movement.cpp); if present, the test is a regression guard and says so. Run → FAIL.
- [ ] **Step 3: Implement** per spec 1a. Order inside `moveCost(unit, ..., fromHexId, toHexId)`: seed (existing sum; T4 will add the overlay inside `terrainEffectSum`) → `max(seed,0)` → legality `1 ≤ seed ≤ 19` else blocked → `roadIdBetween(map, transFx, toHexId, fromHexId)`: `dir = directionToward(toHexId, fromHexId)`; side digit k of `roadCode` = `(code / 10^(5−k)) % 10` (leading digit = code / 10^6 is the road TYPE, not a side); if digit > 0 the first mask bit present in probe order 0x100→0x200→0x4000→0x2, else the same on `railCode` with 0x400→0x800, else none → cost = seed unless a road id resolved: `contig = terrFx.find(id, class, formation)->contig`; `contig == 888 → seed + 2`; `contig == 0 → seed`; else `contig` → climb: `if cost != 0 && to.elevGrid > from.elevGrid: cost += delta` → `cost > 0 ? cost : kBlockedMoveCost`. Keep `kBlockedMoveCost` semantics. `executeMove`'s per-step spend uses the same function with the actual previous hex; add the `mp == 1 → 0` quirk if absent. Rewrite `movement.h`'s header disclosure block: ZOC (pin step 5, `state_IsZocHex` untraced), the coast/water pattern gate in `FUN_00415680` (naval classes 11/12), and the Flee column's parallel road treatment (no flee path in the port) are DISCLOSED, not ported; the stale "T15 DEFERRED ITEM" text is deleted.
- [ ] **Step 4: Green; grind AFTER + eyeball; BULL1 probe again (expect a larger reachable set along the road corridor — cite `re/oracle/31-move-range-shading.png`).** Mutation: SUM on road steps → (a)/(e) fail; drop climb → (c); drop the upper bound → (d); flip the digit order (side k at 10^k) → (a) fails on 6837.
- [ ] **Step 5: Full gates; commit** `git add engine/src/rules/movement.h engine/src/rules/movement.cpp engine/src/rules/combat.cpp engine/tests/movement_test.cpp` → `feat(rules): movement-cost model — road-following Contig?, climb penalty, [1,19] gate (Stage 10 T2, #12)`.

### Task 2b: Friendly-stack TRANSIT — the pair gate applies to destinations only (ANDY VETO OPEN)

**Found by Task 2 (2026-09-09):** three Confederate infantry stand ON the
anchor road (6837/6836/6834, real BULL1.UDT placement), and the port's
uniform Stack-pair gate (`stackPairAllowed`, applied inside `stepCost` to
EVERY hex entered) blocks Radford's cavalry from even passing through them,
so `legalMoves` never reaches 6931 on the untouched turn-1 state. The
original's flood-fill step function `state_MoveStepLegalCost` (`0045e900`,
`re/notes/orders.md:183-189`) blocks only at the 2-occupant cap (plus naval
movers vs any occupant); the pair rule's human-path enforcement site is the
open thread GH #15 and is a DESTINATION refusal Andy observed in play, not a
transit rule. The owner's Stage 7 "apply uniformly" ruling never considered
transit. Proposed: transit through a single friendly occupant is legal
(terrain cost applies); the pair gate refuses such a hex only as the
path's ENDPOINT (`legalMoves` omits it; `executeMove` refuses it as a
destination; `computeMovePath` may route through it); the cap-2 block stays
on transit and destination alike. Andy may veto at Checkpoint 2 (keep the
uniform block) — until then Task 2's corpus tooth isolates via eviction.

**Files:** Modify `engine/src/rules/movement.{h,cpp}` (`stepCost` returns a
transit-vs-endpoint classification or `floodFillMoveRange` tracks an
`endpointBlocked` set), tests `engine/tests/movement_test.cpp`,
`engine/tests/corpus_battle_test.cpp` (the eviction in Task 2's tooth
becomes unnecessary — drop it and assert the road route on the REAL turn-1
state).

- [ ] **Step 1: Failing tests `[RE 0045e900 / orders.md:183-189]`:** synthetic: cavalry A, friendly infantry B on the only road hex between A and target T: `legalMoves` contains T (via B's hex) but NOT B's hex; `computeMovePath(T)` passes through B's hex; `executeMove(B's hex)` refuses; a cap-2 hex on the way blocks both transit and endpoint; `[corpus]` Radford at 18 MP on the REAL BULL1 turn-1 state reaches 6931 at 16 via the road.
- [ ] **Step 2: Implement** with ONE classification point (no second copy of the gate logic). AI planner: `legalMoves` semantics unchanged for it (destinations only).
- [ ] **Step 3: Mutation** — apply the pair gate on transit again → the transit tests fail. Full gates; commit `git add ...` → `fix(rules): friendly-stack transit — the Stack-pair gate refuses destinations, not passage (Stage 10 T2b)`.

### Task 3: Corpus overrides become teeth; AI-suite sweep

**Files:** Modify `engine/tests/corpus_battle_test.cpp` (`:421-433`, `:453-463`, `:610`, `:680`, `:795`, `:822-828`); any AI test that flips.

- [ ] **Step 1:** DELETE the three move top-ups (`:433`, `:610`, `:795` — `mp = 30` before the marquee `executeMove(6938→6931)`); rewrite `:421-432` to the pin's Headline 1/2 facts (the 18→8 anchor was the turn-2 dump; the real turn-1 route is the 8-step road at 16). Add a `REQUIRE(st.units[radford].mp == 2)` after the marquee move in the `runBull1Script` site (`[RE orders.md: STATIC PIN corpus check]`).
- [ ] **Step 2:** KEEP the attack top-ups (`:463`, `:828`) and the repeated-rounds reset (`:680`); rewrite their comments: "2 MP remain after the real 16-MP road move; the melee Attack charge at 7030 (Grass, class 5/formation 0) is 10 — unaffordable in the original too, which attacked on TURN 2; topped up here to test the attack MATH in isolation (deliberate fixture, not a claim about the original's turn structure)".
- [ ] **Step 3:** Full suite. For every failing AI/other test: justify the flip against road-following or climb in the test's own comment and re-derive the new expected value, or STOP. Record the census in the task report (the recon predicts zero AI flips).
- [ ] **Step 4: Full gates; commit** `git add engine/tests/corpus_battle_test.cpp <any flipped test>` → `test(corpus): Radford's road route is the tooth — drop the compensating MP overrides (closes #12)`. Comment on GH #12 with the closure text (anchor re-derived, not measured) — the coordinator does this.

### Task 4: The `.TMD` overlay inside `terrainEffectSum`

**Files:** Modify `engine/src/rules/movement.{h,cpp}` (`terrainEffectSum` + its `TerrainModContext`), every caller that must supply weapon range for the Attack column (`combat.cpp:381` attack; others pass a context without range — read the table), `docs/formats/tmd.md`; tests `engine/tests/movement_test.cpp` (+ one `[corpus]` case).

- [ ] **Step 1: Grind BEFORE** (cover/morale reads on modded hexes change; HARDEE1 has 112 modded hexes, 9 Move-affecting).
- [ ] **Step 2: Failing tests `[RE 00414bc0 / 00414c40:99-121]`:** synthetic map with `terrModIdx = 3` and a `.TMD`-shaped 72×5 table where row 3 = `{7, 1, 2, 3, 4}`: `terrainEffectSum(..., &TerrFxRow::move)` = seed + 1; `&TerrFxRow::attack` = seed + 2 when `ctx.weaponRange == 0` and seed when range ≥ 1; `coverPrepared` = seed + 4; `coverNatural` = seed + 3; `morale` = seed + 7; `digIn`/`rest`/`form` untouched; `terrModIdx = 99999` → no overlay; `terrModIdx = 72` → no overlay (range check `[0,71]`). `[corpus]` BULL1: a hex whose `terrModIdx` row has col 1 = 1 (pick from the 35 — e.g. the first of 2030/2031/2126… after verifying its row) costs seed + 1 for Radford. Run → FAIL.
- [ ] **Step 3: Implement.** `terrainEffectSum` takes the scenario's `.TMD` table (where does the port hold it? — `ScenarioSet`/`ScenarioMap`; find the parsed table the renderer uses and pass THAT, do not re-parse) and a `TerrainModContext{int weaponRange = -1}`; the overlay applies after the row fold and before the caller's own gates, per the spec's column table; Attack only when `weaponRange == 0` (`-1` = unknown → no Attack overlay, DISCLOSED in the comment). `moveCost` applies `max(0)` after. `tmd.md`: columns 0-4 semantics + the `+0x94` index + the six-argument `FUN_00414bc0` frame layout.
- [ ] **Step 4: Green; grind AFTER; explain deltas. Mutation:** drop one column mapping → its test fails (do all five).
- [ ] **Step 5: Full gates; commit** `git add ...` → `feat(rules): .TMD terrain-mod overlay in terrainEffectSum (Stage 10 T4; STATIC PIN step 1)`.

### Task 5: DigIn/Rest boolean fold + the pin corrections in `orders.md`

**Files:** Modify `engine/src/rules/movement.{h,cpp}` (`TerrainEffectSum` gains `rows`/`anyZero` or a sibling `terrainAllRowsNonZero`), `engine/src/rules/orders.cpp:530,561`, `re/notes/orders.md` (STATIC PIN step 1 + the "Follow-ups (a)" line); tests `engine/tests/orders_test.cpp`.

- [ ] **Step 1: Failing tests `[RE 00414c40 (_DAT_00501fd8/fdc = 1) + 004149e0 (zero-if-row-zero)]`:** a two-row hex (mask with two bits) where row A has `digIn = 1`, row B `digIn = 0` → `applyDigIn` refuses ("Cannot dig in here"); both nonzero → allowed; same for `rest`. A sum-based gate passes the mixed case, so these fail today. Run → FAIL.
- [ ] **Step 2: Implement** the all-rows predicate (reuse the id-resolution walk; no second copy of `effectiveTerrFxMask→terrFxIdsForMask→find`), switch both gates. Keep the summed accessors for every other field.
- [ ] **Step 3: orders.md:** strikethrough + CORRECTION on pin step 1 (Morale IS summed, cite `004149e0` `_DAT_00502190 += in_stack_a4`, out-of-order store; DigIn/Rest = all-rows booleans, default record all-zero at file 0xebf10, builder sets 1); Follow-up (a) closed; add the `.TMD` overlay table (T4) under step 1.
- [ ] **Step 4: Green; mutation** — revert to sum → both refusal tests fail. Full gates; commit `git add engine/src/rules/movement.h engine/src/rules/movement.cpp engine/src/rules/orders.cpp re/notes/orders.md engine/tests/orders_test.cpp` → `fix(rules): DigIn/Rest gates are all-rows booleans; STATIC PIN corrections (Stage 10 T5)`.

### Task 6: #23 elevation half of `calcAttackNumber`

**Files:** Modify `engine/src/rules/combat.cpp:1386-1389` (+ `combat.h` comment at `calcAttackNumber`, `attemptRally`'s self-as-opponent note), `re/notes/combat.md` (`FUN_00464f70` section); tests `engine/tests/combat_morale_test.cpp`.

- [ ] **Step 1: Grind BEFORE.**
- [ ] **Step 2: Failing tests `[RE 00464f70:16-26]`:** two otherwise-identical fixtures, opponent hex `elevGrid` = own + 3, attacker weapon Range 2 → attackNumber shifts by exactly `−3 × 0.02` (opponent higher lowers it); Range 1 → shifts by `−(|3|×3) × 0.02 = −0.18`; own higher by 3, Range 1 → `+0.18` (signed square keeps sign); `indirectFire` (`param_4 == 7`) → no term. Run → FAIL.
- [ ] **Step 3: Implement:** `elevationDelta = map.hex(opponent).elevGrid − map.hex(own).elevGrid`; `if (weaponIntCol(unit, weapons, "Range", 0) < 2) elevationDelta = std::abs(elevationDelta) * elevationDelta`; subtract inside the existing expression; the `indirectFire` zeroing stays. Comment: the +0x38 read, the abs-trick bytes (`(x ^ (x>>31)) − (x>>31)` = abs, then `* x`), both call sites' param order.
- [ ] **Step 4: Green; grind AFTER (HARDEE1 unit 2021 — explain any delta by the hexes' elevations). Mutation:** plain abs → the Range 1 tests fail; swap operands → the sign tests fail. Update GH #23 comment text (coordinator).
- [ ] **Step 5: Full gates; rebuild `./build`; commit** `git add engine/src/rules/combat.cpp engine/src/rules/combat.h re/notes/combat.md engine/tests/combat_morale_test.cpp` → `feat(rules): calcAttackNumber elevation term (closes #23)`.

### ANDY CHECKPOINT 2 — movement playtest
Roads cheaper / climbs dearer on BULL1; the reachable shading follows the road corridor; dig-in/rest refusals on mixed hexes; AI mobility feel; a combat clip still sized right (env note). `./build` rebuilt at M1 close.

---

## Milestone 2 — Combat-severity VP + the morale pool

### Task 7: Bounded RE pin — the per-side pool `DAT_004ec19c`/`DAT_004ec1a0` (notes-only)

**Files:** Modify `re/notes/combat.md` (new section "Per-side morale pool (Stage 10)"), `re/annotations/globals.d/*` (name the pair, e.g. `g_SideMoralePool`), `re/annotations/functions.d/*` for `FUN_00463aa0` if reached.

- [ ] **Step 1:** Address-extent xref sweep for `0x4ec19c` and `0x4ec1a0` (grep the decomp for `DAT_004ec19c`/`DAT_004ec1a0` AND objdump the `.text` for `4ec19c`/`4ec1a0` immediates — by-address out-params hazard). List every reader/writer with shard:line.
- [ ] **Step 2:** Pin: initial value (scenario load / `.NSC` / `.SCF` key? or zero-init `.data`), reset (turn reset `004c0970`? campaign?), and every consumer besides `00417d20`'s gate and `00462190`'s writes. If the reset is unpinnable after a bounded dig, WRITE THAT and the port resets at scenario load (disclosed).
- [ ] **Step 3:** Spec review (re-derive every claim). Commit `git add re/notes/combat.md re/annotations/...` → `docs(re): pin the per-side morale pool DAT_004ec19c (Stage 10 T7)`.

### Task 8: #21 — VP/pool outputs of `comboMoraleAndVp`, `BattleState::moralePool`, save format

**Files:** Modify `engine/src/rules/combat.{h,cpp}` (`MoraleDelta` + `comboMoraleAndVp` + the apply site `combat.cpp:~2641`), `engine/src/rules/battle_state.h` (`std::array<int,2> moralePool{}` beside `vpAccrued`), `engine/src/shell/save_file.{h,cpp}` (`moralepool=` in the `[vp]` section, writer + parser), `engine/src/shell/screens/battle_screen.cpp` (`buildSaveGame` — whole-copy of state already? VERIFY, ledger S9-2 touch point 6), tests `engine/tests/combat_severity_test.cpp`, `engine/tests/save_file_test.cpp` (fixture at a NON-default `moralePool`, equality helper).

- [ ] **Step 1: Grind BEFORE.**
- [ ] **Step 2: Failing tests `[RE 00462190:165-173, :267-270; combat.md:4295-4303 constants]`:** with a known delta `d` per side: `pool[side] += d`; `vpHexValue[side] += round(d × 10.0 × 0.01)`; `vpAccrued[side] += same`; attacker block fires ONLY when `d < 0 || param_1 == 0` (the spec reviewer's re-derivation of `param_1` decides the test's name; write the test from the shard gate as-is and let review adjust); defender block unconditional; rounding = `combat_DrlRoundToInt` (the port's `roundHalfAway`). Save: fixture `moralePool = {7, -3}` round-trips; equality helper compares it; `buildSaveGame` populates it (a test that mutates `moralePool` on the screen's state and checks the built SaveGame). Run → FAIL.
- [ ] **Step 3: Implement.** Side-index derivation from RAW DISASM (objdump `0x462190..0x4624a0`): which `[esi+…]`/`[edi+…]` side each block indexes — write it in the code comment with the byte offsets. `MoraleDelta` gains `attackerVp/defenderVp/attackerPool/defenderPool` (or the quality review's shape); the apply site adds to `state.vpAccrued/vpHexValue/moralePool`. Hex-capture VP writer untouched.
- [ ] **Step 4: Green; grind AFTER (VP columns now move; morale unchanged — assert that in the report). Mutation:** drop the `×0.01` → VP tests fail; swap side indices → fail; drop the attacker gate → fail; drop the parser line → save fixture test fails.
- [ ] **Step 5: Full gates; rebuild `./build`; commit** `git add ...` → `feat(rules): combat-severity VP accrual + per-side morale pool (closes #21)`. GH #21 closure comment (coordinator).

---

## Milestone 3 — Manual Rally + rout move-block

### Task 9: The rout move-block (rules + AI filter); delete the compensating deviation

**Files:** Modify `engine/src/rules/movement.{h,cpp}` (`legalMoves`, `executeMove`; DELETE `:378-387`), `engine/src/rules/battle_state.h:59-61` (comment), `engine/src/rules/ai_planner.cpp` (move-candidate emission — `emitArmForUnit` `:888` and the group move paths; attacks stay eligible), tests `engine/tests/movement_test.cpp` (DELETE the `:684` deviation test; add the gate tests), `engine/tests/ai_planner_test.cpp`, `engine/tests/ai_turn_test.cpp`.

- [ ] **Step 1: Failing tests:** `[RE 0045bd70:30]` a routed unit (`outcomeCode == 2`) → `legalMoves` empty; `executeMove` → `{false, kRoutedMoveRefusal}` and state unchanged; `outcomeCode == 0/1/5` unaffected; `[RE 00416c10 — no +0xac gate]` a routed unit CAN still `resolveAttack` (existing attack fixture with `outcomeCode = 2` → `r.ok`); `[INV]` `planAiTurn` on a fixture with one routed unit emits no move order for it but may emit an attack; `[INV]` a completed move by a non-routed unit leaves `outcomeCode` untouched (the deviation is gone — a unit with `outcomeCode == 1` stays 1). Run → FAIL.
- [ ] **Step 2: Implement.** One gate at the top of `floodFillMoveRange` (covers `legalMoves` + `computeMovePath`) and `executeMove`; `kRoutedMoveRefusal` = the original's rejection string (T10 pins it from `re/export/strings.txt`; until then the literal "This unit has routed and cannot move." with a `TODO(T10)` that T10 MUST clear — the only sanctioned placeholder, tracked). Planner: skip `outcomeCode == 2` in move-candidate selection, cite the gate. Delete the deviation + its test; rewrite the `battle_state.h` comment (the writers are now: rout resolution → 2; `sweepRoutedUnitsForRally` success → 0; T11's 'Y' → 0).
- [ ] **Step 3: Green; mutation** — remove the `executeMove` gate → the refusal test fails; remove the planner filter → the AI test fails. Full gates; commit `git add ...` → `feat(rules): rout move-block — routed units cannot move until rallied (Stage 10 T9, #20)`.

### Task 10: Bounded RE pin — the manual Rally command family (notes-only)

**Files:** Modify `re/notes/orders.md` (new "Manual Rally (Stage 10 pin)" section beside the §1 'B'/'Y' rows), `re/annotations/functions.d/*` (`FUN_00463aa0`, the builders `0044c3d0`/`0044c430`), `docs/formats/spread.md` (UNITTYPE col3 `+0x30` name).

- [ ] **Step 1:** `payload` (`param_1[1]` of the apply handlers): read the two builders `0044c3d0`/`0044c430` — what they store at dword 1 (a loss count? a constant? `FUN_00463aa0`'s result?). Raw push-sequence read if the decomp drops it.
- [ ] **Step 2:** `FUN_00463aa0(unitIdx)` — the rally cost: full derivation with constants raw-PE-verified.
- [ ] **Step 3:** UNITTYPE `+0x30` (col3): name it from its readers (grep `0x30` reads off `g_UnitTypeTable` across the decomp; the SPREAD header gives the column name — `spread.md:47` maps col3 → `+0x30`).
- [ ] **Step 4:** the `+0xe4` dword 'Y' zeroes (`unk_0xd4[0x10..0x13]`): identify from its other readers/writers or DISCLOSE as unidentified (then the port does not model it).
- [ ] **Step 5:** the three strings: rejection (`DAT_005e10ac` title + `DAT_005e0d4c`), insufficient (`DAT_005e0dd4`, `%d`/`%d` args = cost, pool), not-enough-MP — resolve via `re/export/strings.txt` and the string-resource ids (the `combat.tsv:83` row shows the idiom: `string_2.txt id 31`). Record exact text.
- [ ] **Step 6:** Spec review re-derives all five. Commit `git add re/notes/orders.md re/annotations/... docs/formats/spread.md` → `docs(re): pin the manual Rally command family — payload, cost, MP floor, strings (Stage 10 T10)`. T9's `TODO(T10)` string literal is replaced in the same commit (add `engine/src/rules/movement.cpp` to the add list).

### Task 11: `rules::applyManualRally`

**Files:** Modify `engine/src/rules/orders.{h,cpp}` (new order beside `applyRest`/`applyDigIn`), `engine/src/rules/combat.h` (`historyStat` disclosure at `:~708` — the Rally writers are now ported), `engine/src/rules/battle_state.h:61-62`; tests `engine/tests/orders_test.cpp`, `engine/tests/attrition_test.cpp`.

- [ ] **Step 1: Failing tests `[RE 00417d20 / 00463b40 / 0044c850 / 0044ca90 / T10 pin]`:**
  - refusal A: `mp < UNITTYPE.<col3 name>` → `{attempted=false, refusal=kRallyNotEnoughMp}`; state untouched.
  - refusal B: `moralePool[side] < rallyCost(unit)` → `{attempted=false, refusal=kRallyInsufficient}`; untouched.
  - not routed → `{attempted=false}` (the original's click path only reaches Rally when `+0xac == 2`).
  - success on roll k ≤ 5 (seeded rng, fixture whose attackNumber clears the class threshold): `succeeded=true, rollsUsed=k`, `outcomeCode == 0`, `mp == 0`, `historyStat += payload*4`, `moralePool[side] += strength*payload/-10` (integer division toward zero as C does — write the test with a negative-result case).
  - failure after 5 rolls: `succeeded=false, rollsUsed=5`, `outcomeCode == 2` (still routed), `mp == 0`, the SAME historyStat and pool deltas.
  - undo stack cleared on any attempted rally (`[RE orders.md §4 barrier orders]`).
  - `[INV]` the five-roll loop consumes exactly `rollsUsed` rng draws per roll's own draw count (continuation-equality guard: seeded twin runs agree).
  Run → FAIL.
- [ ] **Step 2: Implement.** `struct ManualRallyResult { bool attempted; bool succeeded; int rollsUsed; ManualRallyRefusal refusal; }`; `ManualRallyResult applyManualRally(BattleState&, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons, const ScenarioMap&, const TileInfoTable&, const TerrFxTable&, const TransFxTable&, Rng&, UndoStack*)`. Loop `for k in 1..5: if attemptRally(...) break` (reuse — do NOT copy the threshold table). Apply per spec 3b; the `+0xe4` clear only if T10 identified it. Update `combat.h`'s historyStat disclosure (two of three writers ported; HTHCF stays #25).
- [ ] **Step 3: Green; mutation** — loop bound 4 → the five-roll test fails; drop the pool debit → fails; 'B' clears outcomeCode → fails; drop `undo->clear()` → fails. Full gates; commit `git add engine/src/rules/orders.h engine/src/rules/orders.cpp engine/src/rules/combat.h engine/src/rules/battle_state.h engine/tests/orders_test.cpp engine/tests/attrition_test.cpp` → `feat(rules): manual Rally order — five-roll attempt, 'Y'/'B' consequences, historyStat writers (Stage 10 T11, #20)`.

### Task 12: Shell — unit-panel click → Rally flow

**Files:** Modify `engine/src/shell/screens/battle_hud.{h,cpp}` (`bool panelClicked(const UiEvent&, int side) const` using `panelRect(side)`; the `:232-237` "left unwired" note is now resolved — say so), `engine/src/shell/screens/battle_screen_input.{h,cpp}` (`std::optional<ManualRallyRequest> prepareManualRally() const` — the `prepareRestModal` idiom: selected own-side unit, routed, not AI turn), `engine/src/shell/screens/battle_screen.{h,cpp}` (dispatch beside `:1732-1740`; refusals via `showNotice` with T10's strings; the confirm modal via the `confirmModal_`/`confirmModalCommand_` idiom with a new `kRallyConfirm` purpose or a dedicated `rallyModal_` — quality review rules; on Yes → `applyManualRally` → result notice + `combatLog_->writeLine(...)`); tests `engine/tests/battle_screen_test.cpp`.

- [ ] **Step 1: Failing tests (headless `BattleScreen`, the `clickFileMenuEntry`/`buttonClicked` test idioms):** click inside `panelRect(side)` with a routed own unit selected → the confirm modal opens with the pinned text; Yes → `applyManualRally` ran (outcomeCode 0 or still 2, `mp == 0`, a combat-log line); No → nothing; click with a non-routed unit → no modal (no gesture); refusals A/B → `noticeText()` equals the pinned strings; AI turn → inert; modal-open → refused via the existing modal guard (`battle_screen.h:540`). Wiring tests are silently-wrongable → mutation-verify (drop the dispatch → the modal test fails; swap Yes/No → fails).
- [ ] **Step 2: Implement.** Keep `BattleScreen` SDL-free. Strings from T10.
- [ ] **Step 3: Quartz verification (env note):** launch `./build/cwg2 --data iso/CWG2DATA`, drive a unit to rout via `--grind`-style dev seam or a saved game with a routed unit (`--load-save`), inject a click at the panel rect in 640×480 logical coordinates, `screencapture`, confirm the modal renders and the click lands at 1×. Attach the capture path in the report.
- [ ] **Step 4: Green; full gates; rebuild `./build`; commit** `git add ...` → `feat(shell): Rally from the unit panel — confirm, five rolls, notices, combat log (Stage 10 T12, closes #20)`. GH #20 closure comment (coordinator).

### ANDY CHECKPOINT 3 — rally playtest
Get a unit routed; it cannot move but can attack; the panel click rallies it (or fails five times and stays routed); MP zeroed; the auto-rally at half-start still fires; the pool/VP numbers move on the report screen.

---

## Milestone 4 — Close-out

### Task 13: Close-out

- [ ] **Step 1:** Self-audit (fresh subagent): marker sweep (TODO/OPEN/APPROXIMATION → FIXABLE-NOW / NEEDS-ORACLE / DEFER-to-GH), ledger check (S9-1..S9-6 + Stage 8 items 1/5/6/13; new Stage 10 items appended below), seeded-suite determinism 3×, stale-note sweep (orders.md pin, mhx.md, tmd.md, combat.md #21/#23/pool sections, GH #12/#20/#21/#23 text), save/load anchors still green.
- [ ] **Step 2:** `stage10-progress.md` memory closed with the resume point; PR body per house style (what shipped, the pin corrections, the two checkpoints, the deferred list, the `#3` retitle done); Andy squash-merges.

---

## Quality fold ledger (Stage 10 — new items append here at task closes)

Carried from Stage 9 (plan `2026-07-31`, bottom): S9-1 (numbered-section loop watch, n=3), S9-2 (SIX save-field touch points — T8 hits all six), S9-3 (bare `false` on `saveGamesEqual`), S9-4 (main/doLoad dup WATCH), S9-5 (SaveGame/Restore cross-ref comment — fires if T8 touches either header), S9-6 (cap-binds leader helper at the 4th site). Stage 8 carry: item 1 (dispatch-file banner on touch), item 5 (runScreenshotMode options struct at the next param), items 6/13 (combat_morale_test size watch — T6 rechecks).

S10-1. `hexId → (col,row)` decode (`id/100`, `id%100`) is hand-rolled 3× in
   movement.cpp (`hexAt` :14-15, `legalMoves` :153-154, `directionToward`
   :66-77) with no shared helper anywhere in engine/. FOLD at the next
   movement.cpp touch = Task 2: promote `hexColRow(int id)` and use it at
   all three sites. [T1 quality]

S10-2. Unit-class resolution now lives twice across the layering seam:
   movement.cpp's file-local `resolveUnitClass` (T2 fold of a 2-copy) and
   combat.h's `unitClassOf` (15+ sites). combat.h includes movement.h, so
   movement.cpp cannot call the latter. WATCH: if a 3rd home appears, hoist
   ONE accessor into movement.h (the cycle-free shared home, same story as
   `unitStackOf`). [T2 quality]

S10-3. movement.cpp is 618 lines after T2b (was 393 at branch cut). Seams:
   terrain-sum + road-cost resolution / flood-fill core (evalStep,
   floodFillMoveRange, legalMoves, computeMovePath) / executeMove. WATCH:
   split into movement_cost.cpp + movement_flow.cpp at the next growth
   touch (T9 adds the rout gate — if it pushes past ~700, split then). Also
   fold at the next touch: the inline transit-only insert comment
   (~:243-247) → a one-line pointer to the BUG FIX block; the 4-line
   annotation on the infantry+artillery test (movement_test.cpp:460-463) →
   one sentence. [T2b quality]
S10-4. FLAKE (unconfirmed): T2b's implementer saw battle_screen_test.cpp's
   "Wave 6 Task C" shading test fail under `ctest -j8` (passes -j1 and
   standalone, on unpatched code too); the spec reviewer could not
   reproduce it in 10 parallel runs. Close-out's determinism sweep runs
   the suite -j8 ×3 and records the outcome. [T2b spec review]

S10-5. A BattleScreen modal owner has FOUR non-compiler-enforced touch
   points: the unique_ptr member, anyModalOpen()/the tick() gate list,
   handleEvent routing, and render(). Task 12 added rallyModal_ to three
   and missed render() — the headless tests assert modal state, never
   pixels, so two reviews passed it; the owner's playtest caught the
   frozen screen. FOLD at the next battle_screen touch: one owner list
   (e.g. a small array/vector of the modal slots, or a single "active
   modal" slot + purpose enum) so the four sites become one; and every
   new modal gets a render test. [T12c]

S10-4 CLOSE-OUT RESULT: not reproduced — 3× `ctest -j8` full runs
   (1173/1173 each) + 20 standalone runs of the Wave 6 Task C shading
   test all pass. Kept as a note; no issue. Separately, the audit found a
   PRE-EXISTING (Stage 7) assertion-count drift in ai_battle_e2e_test's
   4-turn BULL1 case (1525 vs 1528, all passing) → GH #31. [T13 audit]

Open items now tracked in `docs/superpowers/QUALITY-LEDGER.md` (2026-09-10); this section is history.
