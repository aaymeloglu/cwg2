# CWG2 Stage 10 — Movement Fidelity, Combat-Severity VP, and Manual Rally: Design

**Date:** 2026-09-09
**Status:** Approved (brainstorm 2026-09-09; design sections approved "Proceed")
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md`
**Previous stage:** `2026-07-31-cwg2-stage9-saveload-and-mobility-design.md` (Stage 9 =
PR #29 squash-merged @ 5338783; PR #30 cleanup @ 5bcb13d)
**Branch:** `stage10-mobility-and-rally` (cut from main @ 5bcb13d)

## Goal

A Medium stage (owner decision, brainstorm 2026-09-09): finish the movement-cost
model the Stage 9 static pin left unported, port the combat-severity VP term,
and port the manual Rally action with the rout move-block. Delivered as four
serial milestones with two playtest checkpoints.

1. **Movement fidelity (M1)** — Stage 9 plan Task 7 (road-following `Contig?`
   cost, climb penalty, corpus overrides become teeth) plus the ride-alongs the
   pin and this brainstorm's recon exposed: the `.TMD` overlay, the DigIn/Rest
   boolean fold, the `[1,19]` legality gate, and #23's elevation half.
2. **Combat-severity VP (M2)** — #21: the VP half of `FUN_00462190` beside the
   already-ported morale half, plus the per-side morale pool that M3 spends.
3. **Manual Rally + rout move-block (M3)** — #20's remaining half, wiring
   `historyStat` per Stage 9 Task 9's disclosure.
4. **Close-out (M4)** — self-audit, ledger, PR.

End state: movement costs match the original on the pinned Radford anchor (8
road steps × 2 = 16 ≤ 18; the straight column route unaffordable) and on every
modded/mixed hex; battle grading counts combat severity; a routed unit cannot
move until rallied, and the player can attempt a Rally with the original's
preconditions, roll loop, costs, and consequences.

## Decisions (brainstorm, 2026-09-09)

1. **Anchor = #20 manual Rally + move-block; opener = Task 7.** Size Medium:
   two rules lanes (movement, combat) and one shell lane (Rally UI). #22, #25,
   #27, #28, the ZOC rule, the coast gate and the move-and-attack approach
   charge stay filed (see Out of scope).
2. **Ordering: M2 before M3.** The manual Rally's affordability gate reads a
   per-side accumulator (`DAT_004ec19c`/`DAT_004ec1a0`, 2-element side-indexed
   pair) that `FUN_00462190` writes alongside its VP writes
   (`00462190:165-173` attacker block, `:267-270` defender block, both
   `(&DAT_004ec19c)[side] += delta`). #21 creates the pool; #20 spends it.
3. **Rally trigger = faithful.** The original's manual Rally is a click on the
   unit's own portrait/status box (`PC_UNIT1` `0047b6f0` →
   `input_HandleUnitActionClick` `00417d20`), not a button-bar slot and not a
   menu command. The port mirrors that: clicking the unit panel while the
   selected unit is routed starts the Rally flow. No new button.
4. **The AI does not use manual Rally.** The only caller of
   `combat_DrlAttemptRally(unit, 0)` is the click path; the AI keeps the
   automatic half-start roll (`sweepRoutedUnitsForRally`) only. Disclosed.
5. **The morale pool is state.** `DAT_004ec19c[side]` becomes a per-side
   `BattleState` field, saved (ledger S9-2: all SIX touch points), because M2
   writes it and M3 reads it. Its reset/initial semantics are pinned in M2.
6. **Attacks are not blocked for routed units.** `state_ValidateMoveOrder`
   (`0045bd70:30`) blocks MOVE orders only; the attack click dispatcher
   (`00416c10`) has no `+0xac` gate. The port must not over-generalize.
7. **Three corrections to the Stage 9 STATIC PIN** (found 2026-09-09 from
   `re/export/decomp/004149e0_FUN_004149e0.c`, `00414c40_state_BuildTerrainEffects.c`,
   `00414bc0_FUN_00414bc0.c` and raw PE bytes) are recorded in
   `re/notes/orders.md` with the strikethrough + CORRECTION convention as part
   of M1 — see M1 below. The pin's movement model itself is unchanged.
8. **Issue #3 retitled** (done 2026-09-09): "Deferred: optional game-art theme
   for the ex-Win32 dialog screens".

## Milestone 1 — Movement fidelity

### 1a. Task 7: the cost model (Stage 9 plan Task 7, as rewritten 2026-09-08)

Per `re/notes/orders.md` "STATIC PIN (Stage 9, 2026-09-08)". Step S→D:

- **Seed** = summed terrain Move over the resolved TERRFX ids of D (the port's
  existing `terrainEffectSum(..., &TerrFxRow::move)`), then the `.TMD` overlay
  (1c), then `max(Move, 0)`.
- **Road-following:** find `dir ∈ 0..5` with `neighbor(D, dir) == S`
  (`hexNeighbors` parity table, `movement.cpp:57-64`, same order as
  `FUN_00474650`'s 18-int table); if D's `.MHX` field 11 (road 7-digit code:
  leading digit = road type, six side digits, side k = digit at 10^(5−k)) has
  side-`dir` digit > 0, the road id is the first of D's mask bits present in
  probe order 0x100 Road → 0x200 Major Road → 0x4000 Sunken Road → 0x2 City;
  else the same over field 14 (rail code) with 0x400 Rail → 0x800 Un-Rail. If a
  road/rail id resolves, the step costs that row's `Contig?` value (TERRFX
  column 5, currently unparsed → new `TerrFxRow::contig`); `Contig == 888`
  (Abatis) → +2 flat; `Contig == 0` → the seed (the original's `Move < 1 →
  restore saved seed`). Flee gets the same treatment (port has no flee path;
  disclose).
- **Legality:** the seed Move must be in **[1, 19]** (`FUN_00415680`), else
  blocked. The port's strictly-positive gate (`movement.cpp:241`) gains the
  upper bound. The coast/water 7-digit pattern rule in the same function gates
  naval classes only — disclosed, not ported.
- **Climb penalty:** `if Move != 0 && D.elev > S.elev: Move += D.elev − S.elev`
  (`.MHX` field 6 `elevGrid`, hex record `+0x38`). Descending is free.
- **Unported, disclosed:** ZOC (step 5 of the pin), the coast gate.

New code the recon confirmed does not exist: `TerrFxRow::contig`; named
road/rail mask-bit constants (the only existing bit groups are AI heuristics in
`ai_planner.cpp:626/730`, not to be reused); a direction-from-neighbor lookup
(`kOppositeDir` in `combat.cpp:27` is a rotation, not this); semantic names
for `MapHex::u6/u11/u14` (`map.h:17-42`, parsed at `map.cpp:23/28/31`) →
`elevGrid`/`roadCode`/`railCode` with `mhx.md` updated. `moveCost` gains a
FROM hex; `stepCost`/`floodFillMoveRange`/`computeMovePath`/`executeMove`
thread it. `combat.cpp:1758`'s `moveCost` call is the one caller outside
movement/tests — the plan names how it supplies FROM.

**Corpus overrides → teeth.** `engine/tests/corpus_battle_test.cpp` has SIX
`mp = 30` sites, not two: three marquee-move top-ups (`:433`, `:610`, `:795`)
and two attack top-ups (`:463`, `:828`) plus the repeated-rounds reset
(`:680`). The three move top-ups are DELETED (Radford's real 18 MP must reach
6931 via the road at 16). The attack top-ups STAY as disclosed isolation
fixtures with corrected comments: after a 16-MP road move Radford has 2 MP
left and the melee Attack charge at 7030 is 10 (Grass, class 5/formation 0),
so a same-turn attack is unaffordable in the original too — the original
attacked on TURN 2 (pin Headline 1). The stale "known-inflated spend"
citations at `:421-432` and `:453-462` are rewritten.

**Tests (all `[RE orders.md: STATIC PIN]`):** (a) road step 6938→6837 costs 2
not 3; (b) non-road step 6938→6937 costs 3, 6932→6931 costs 6; (c) climb adds
the ascent, descent adds nothing; (d) 6837's code 2101010 opens sides toward
6836/6938/6738 exactly; (e) with real 18 MP and no override
`computeMovePath(6938→6931)` is the 8-hex road route at 16 and the column
route is not in `legalMoves`; (f) the [1,19] gate (a synthetic 20-cost hex is
blocked). Mutation targets: SUM on road steps → (a)/(e); drop climb → (c);
flip digit order → (d); drop the upper bound → (f). AI suites: the recon found
no AI test asserting a numeric reachability on a corpus map; any flip is still
justified per the Task 7 rule or STOPs.

### 1b. Pin corrections + the DigIn/Rest boolean fold

From `FUN_004149e0` (the per-row fold; accumulator R2 mirrored at
`DAT_00502158`, row R1 at frame `+0x6c`; record layout ID0 Class1 Formation2
Contig3 Move4 Form5 Attack6 Flee7 DigIn8 Rest9 Prepared10 Natural11 O-Move12
H-Move13 Morale14 …):

1. **Morale IS summed** — `_DAT_00502190 = _DAT_00502190 + in_stack_000000a4`
   (R2[14] += R1[14]); the line is emitted out of order after the +0xcc line,
   which is why the pin read it as never-folded. The port's existing
   `&TerrFxRow::morale` reads (`combat.cpp:1295/1384`, `refreshUnitMorale`,
   #23's terrain half) are CORRECT and stand. orders.md pin step 1 gets the
   strikethrough + CORRECTION.
2. **DigIn and Rest are booleans.** `state_BuildTerrainEffects` copies the
   default record `DAT_004edb10` (raw PE `.data` file offset 0xebf10: all 25
   dwords are 0) then sets `_DAT_00501fd8 = 1` (+0x20 DigIn) and
   `_DAT_00501fdc = 1` (+0x24 Rest) explicitly; each folded row then
   `if (R1.DigIn == 0) R2.DigIn = 0` and `if (R1.Rest == 0) R2.Rest = 0`. So
   the built value is 1 iff EVERY resolved row is nonzero. The port's gates
   (`orders.cpp:530` `applyDigIn`, `:561` `applyRest`) test `sum != 0`, i.e.
   ANY row nonzero — divergent on mixed multi-row hexes. Fix: a boolean
   all-rows predicate on `terrainEffectSum`'s resolved rows (or a sibling
   helper), used by both gates. Pin step 1's "Dig In? never folded" is
   corrected to this shape.
3. **The `.TMD` overlay** — see 1c.

### 1c. The `.TMD` terrain-mod overlay in `terrainEffectSum`

`state_BuildTerrainEffects` (`00414c40:99-121`): if the hex's `terrModIdx`
(`.MHX` field 16, hex record `+0x94`) is in [0, 71], `FUN_00414bc0` overlays
`g_TerrainMods[idx*5 + 0..4]` (the scenario's `.TMD` row, `docs/formats/
tmd.md`) onto the built record, with the attacker's weapon Range
(`g_WeaponTable + 0x8c`) as a sixth argument:

| record field | += `.TMD` column | gate |
|---|---|---|
| Move (+0x10) | col 1 | — |
| Flee (+0x1c) | col 1 | — |
| Attack (+0x18) | col 2 | weapon Range == 0 only |
| Prepared cover (+0x28) | col 4 | — |
| Natural cover (+0x2c) | col 3 | — |
| Morale (+0x38) | col 0 | — |

Then `Move = max(Move, 0)`. The port parses `.TMD` and `terrModIdx` but applies
them only in rendering (`map_renderer.cpp:365`, `modifier_cells.h`); zero
references in `rules/`. Corpus: BULL1 has 84 modded hexes (rows 8-21, 35-36,
49-52, 68-71), 35 of them Move-affecting; HARDEE1 112 modded, 9 Move-affecting;
none on Radford's road or column routes, so the 16/24 teeth are unaffected.

Fix: `terrainEffectSum` gains the overlay (per-field column map above, the
Attack gate on weapon range — the caller supplies range or the unit's weapon
row). The seed in 1a includes it. Consumers change silently for cover, attack
and morale reads on modded hexes, so this is its OWN task with a grind
before/after and explicit `[RE 00414bc0]` tests per field (mutation: drop one
column mapping → its test fails). `tmd.md` gets the column semantics
(col 0 morale, 1 move/flee, 2 attack-at-range-0, 3 natural cover, 4 prepared
cover; the remaining unidentified status is closed).

### 1d. #23 elevation half of `calcAttackNumber`

`00464f70:16-21`: `elevDiff = elev(opponent hex) − elev(own hex)`
(`param_2` = opponent hex, `param_3` = own hex, both call sites
`00463f20:66-68` and `00464760:45-47` pass `(unit, opponent.currentHex,
unit.currentHex, mode, 0)`), read from hex record `+0x38` = `elevGrid`, skipped
when `param_4 == 7`. Then `00464f70:23-26`: if the attacker's weapon Range < 2,
`elevDiff = abs(elevDiff) * elevDiff` (signed-magnitude square — NOT a plain
abs). The term is subtracted inside the existing `(… − terrainPenalty −
elevDiff) * 0.02`. Replace the `0.0` stub at `combat.cpp:1386-1389` once Task 7
names `elevGrid`; `attemptRally`'s self-as-opponent call yields 0 by
construction (disclose in its comment). Tests: a two-hex fixture differing
only in elevation asserts the exact shift for Range ≥ 2 and the squared shape
for Range < 2; mutation: plain abs → the Range < 2 test fails. Grind
before/after on HARDEE1 (unit 2021) with the delta explained.

### Andy Checkpoint 2 — movement playtest

After M1: MP costs on familiar BULL1 paths (roads cheaper, climbs dearer, the
road corridor in the reachable shading), dig-in/rest refusals on mixed hexes,
AI mobility feel. `./build` rebuilt.

## Milestone 2 — Combat-severity VP (#21) + the morale pool

`FUN_00462190` (`re/export/decomp/00462190_FUN_00462190.c`), per side block,
with `iVar4` = that block's outcome-class-weighted delta (already computed by
the port's `comboMoraleAndVp`, `combat.h:608`, which today returns only
`attackerDelta`/`defenderDelta` and feeds morale at `combat.cpp:2641`):

```
pool[side]        += delta                              // DAT_004ec19c pair
vpHexValue[side]  += round(delta * 10.0 * 0.01)         // g_VpHexValueBySide
vpAccrued[side]   += round(delta * 10.0 * 0.01)         // g_BattleVpBySide
```

Constants raw-PE-pinned (`combat.md:4295-4303`): 10.0 @ `004ea1f8`, 0.01
`g_FormulaSeverityCoverScale` @ `004ea200`. Two facts the implementer must
reproduce, not smooth over:

- **Asymmetry:** the attacker block (`:165-173`) runs only when
  `delta < 0 || param_1 == 0`; the defender block (`:267-270`) is
  unconditional. The spec reviewer re-derives the `param_1` meaning at the
  call sites.
- **Side indices:** `iStack_32c`/`iStack_13c` are struct-copy artifacts in the
  decompile (`combat.md:4270-4278`). The spec reviewer re-derives from raw
  disasm which side each block indexes (the attacker's vs the defender's), not
  from the variable names.

Not a double-count against the hex-capture VP writer
(`movement.cpp:339-361`; `combat.md:4515-4526`). Consumers: `battle_screen.cpp:
356-372` (`computeBattleOutcome`), `report_screen.cpp:140-156`; save format
`[vp]` `victory_pts`/`vphexvalue` already exist.

**The morale pool** `DAT_004ec19c[2]` becomes `BattleState::moralePool[2]`
(name binding for M3), saved with all six S9-2 touch points (struct, writer,
parser, fixture at a non-default value, equality helper,
`buildSaveGame` population). Bounded pin in this milestone: every writer and
reader of `DAT_004ec19c`/`DAT_004ec1a0` (address-extent xrefs, not text
greps), its reset (scenario load? new turn? never?), and its initial value.
If the reset is unpinnable the port resets at scenario load and discloses.
`MoraleDelta` gains the VP/pool outputs or a sibling struct — the quality
review rules the shape.

## Milestone 3 — Manual Rally + rout move-block (#20)

### 3a. Move-block (rules)

`state_ValidateMoveOrder` (`0045bd70:30`) is the FIRST check: `outcomeCode ==
2 → rejection modal, return 0`, before any path work. Port: `legalMoves`
returns empty and `executeMove` returns `{false, <the modal's string>}` for a
routed unit — ONE gate inside movement so every caller (UI at
`battle_screen_input.cpp:77/204/216`, AI at `ai_turn_driver.cpp:183-212`,
dev/test paths) hits it. The AI planner (`ai_planner.cpp:73-107` `formGroups`,
`:1043-1119` carried-group filter) filters only `side` and `men > 0` today and
would queue doomed moves; it additionally excludes `outcomeCode == 2` units
from MOVE candidates (attacks stay eligible, Decision 6). The compensating
clear at `movement.cpp:378-387` and its test (`movement_test.cpp:684`) are
DELETED; `battle_state.h`'s field comment is rewritten. The reachable-range
shading shows nothing for a routed unit (falls out of `legalMoves`).

### 3b. Manual Rally (rules + shell)

Original flow (`00417d20` top-level branch, reachable; the inner duplicate is
dead code as issue #20 notes):

1. Precondition A: `unit.mp >= UNITTYPE[+0x30]` else a "not enough MP" modal.
2. Precondition B: `moralePool[side] >= FUN_00463aa0(unit)` else an
   "insufficient" modal (format string `DAT_005e0dd4`, args cost, pool).
3. `combat_DrlAttemptRally(unit, 0)` (`00463b40`): up to FIVE rolls of
   `calcAttackNumber > threshold(class)` (the port's `attemptRally` is exactly
   one roll — reuse it in a loop); first success → confirm modal → build
   `'Y'` (`0044c3d0`); five failures → confirm modal → build `'B'`
   (`0044c430`). The confirm gates on the modal's Yes sentinel (`DAT_004ea2b8`).
4. Apply (`0044c850` 'Y' / `0044ca90` 'B'), identical except as noted:
   `moralePool[side] += strength * payload / -10`; `historyStat += payload *
   4`; `mp = 0`; 'Y' ONLY: `outcomeCode = 0` (+0xac..+0xaf) and zero the
   +0xe4 dword. Both flush the undo stack (barrier order, like Rest/Dig-In,
   `orders.cpp:549/578`).

Port shape: `rules::applyManualRally(state, unitIdx, …, Rng&, UndoStack*) →
ManualRallyResult {attempted, succeeded, rollsUsed, refusal}` owning
preconditions, the roll loop and both apply paths, so the shell only renders
modals. Shell: `BattleScreenInput` unit-panel click on the selected routed
unit → precondition refusals via `showNotice` → confirm modal → apply →
result notice; combat log line. `historyStat` is wired here (Stage 9 Task 9's
disclosure in `combat.h:~708`; the HTHCF writer stays #25's).

**Bounded RE pins before the build (spec-review re-derived):** the `payload`
field (`param_1[1]`) as filled by the two builders `0044c3d0`/`0044c430`;
`FUN_00463aa0` (the rally cost); the `UNITTYPE +0x30` column (name it in
`spread.md`/`unittype` docs); the `+0xe4` dword 'Y' clears (identify or
disclose); the three modal strings (`DAT_005e10ac`/`DAT_005e0d4c` rejection,
`DAT_005e0dd4` insufficient, the MP one) via `re/scripts` string tooling.
STOP-and-report beats inventing any of these.

### Andy Checkpoint 3 — rally playtest

After M3: get a unit routed (grind or play), confirm it cannot move but can
attack, rally it from the unit panel, see the pool/MP/history consequences,
see the auto-rally at half-start still fire. `./build` rebuilt.

## Milestone 4 — Close-out

Self-audit (fresh subagent): marker sweep, ledger check (S9-1..S9-6 + Stage 8
carry items; new Stage 10 items at the plan's bottom), seeded-suite
determinism 3×, stale-note sweep (orders.md pin corrections, mhx.md, tmd.md,
combat.md's #23/#21 sections, GH #12/#20/#21/#23 close/comment text). PR for
Andy's squash merge; memory `stage10-progress.md` closed with the resume point.

## Out of scope (stay as GH issues)

#22 firePower param_6 toggle (needs the FirePowerContext fold first; own
stage); #25 close-assault toggle (the HTHCF historyStat writer goes with it);
#27 minted-leader triad (stopgap only if a playtest hits leader exhaustion);
#28 `.SAV` import; #17 AI deep-fidelity; #10/#11/#15/#18; the ZOC full-MP rule
(needs `state_IsZocHex` traced); the coast/water legality pattern (naval
classes); the move-and-attack approach-step charge (pin Headline 1). New
deferrals discovered mid-stage go straight to GH issues.

## Testing house rules (binding, unchanged from Stage 9)

Tests assert only [INV] invariants or [RE file:line] cited facts — never
recorded outputs. Mutation-verification per the Stage 8 scoping amendment
(mandatory for [RE]/[INV] rules-behavior tests and anything silently
wrongable; exempt-with-statement for by-construction assertions). Every
rules-behavior task runs the standard HARDEE1 grind (`--grind-unit 2021
--grind-attacks 8 --grind-seed 1`) before and after and explains any delta;
M1 additionally runs a BULL1 move-affordability probe. A test's acceptance
band must be justified by genuine variance, never used to absorb a derivation
disagreement. Raw-PE-byte verification for constants; the decompiler-hazard
list stands (FPU mangling, dropped args, by-address out-params, caller-frame
ESP peeks — `FUN_004149e0`/`FUN_00414bc0` are both of that kind — polarity
ladders, and now: out-of-order emitted stores, the `FUN_004149e0` Morale
lesson). Repo-root data readers get the [corpus]/SKIP guard from day one. Save-
format field additions (M2's pool) hit all six S9-2 touch points. Save/load
anchor invariants (fixpoint, continuation equality) stay green throughout.

## Workflow & gates (binding, unchanged incl. Stage 8/9 amendments)

Brainstorming → this spec → writing-plans → subagent-driven development.
Main thread (Fable) coordinates only; sonnet subagents; fresh implementer per
task. TWO-STAGE review per task: spec reviewer independently re-derives every
RE/data claim from primary sources (finding an error is success), then quality
review per the DRY/simple/reused directive; polish until APPROVE. Every
subagent brief carries: **"never delete files you didn't create; Andy's
untracked files are inviolate."** Read-only investigations never queue behind
writers; provably-disjoint writers may run in git worktrees (symlink
gitignored `iso/`/`gamefiles/` in) with one integration gate at merge;
anything touching `rules/combat.cpp` serializes (M1d, M2, M3b all touch it —
serial). Commit per task, explicit `git add <paths>`. Gates green at every
commit: plain ctest (NO `CWG2_DATA`; ctest authoritative — discovery guard),
LintAnnotations, CheckCoverage --strict 2403/2403 and the promoted file,
re/scripts unittests (36), zero-warning build (the one pre-existing Release
battle_hud.cpp warning excepted), clean tree. Rebuild `./build` after every
milestone. Oracle asks only for what code inspection cannot settle, with the
dead-end trail shown; the read-only rule stands — no debugger sessions this
stage. Input-related verification uses Quartz click injection + screencapture
in the 640×480 logical space, never by asking Andy. clangd's index is
unreliable on this tree — trust the compiler and ctest. Live progress memory:
`stage10-progress.md`, updated at every task closure with a resume point. PR
at the end for Andy's squash merge.
