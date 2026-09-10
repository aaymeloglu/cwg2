# CWG2 Stage 11 — The Charge Order (HTHCF), AI Charge, and the Ledger Fold: Design

**Date:** 2026-09-10
**Status:** Approved (brainstorm 2026-09-10; design sections 1-5 approved)
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md`
**Previous stage:** `2026-09-09-cwg2-stage10-mobility-and-rally-design.md` (Stage 10 =
PR #32 squash-merged @ 1aa26e6; 1173/1173 green)
**Branch:** `stage11-charge` (cut from main @ 1aa26e6)

## Goal

A Medium stage (owner decision, brainstorm 2026-09-10): port the original's
**Charge** order — GH #25's "HTHCF close-assault toggle", which this
brainstorm identified as the Charge command (UNITTYPE column `Charge?`, the
unit's Charge voice, and the "%d Army morale points needed to charge" modal
family) — end to end: the arm gesture on the unit panel with its mode icon,
the morale-pool-priced attack gate with its confirm modal, the attack-time
pool debit, the second-supply rule, melee's second-exchange skip, and the
AI seat's own charge decision. Opened by a notes-only fold of the scattered
quality ledgers into one file, and closed with two small folds (#27 stopgap,
#31 test drift) and the Stage 10 ledger's S10-5 modal-owner fold.

End state: a player can arm a Charge on an eligible unit, see the armed
state on the panel, be refused or asked to confirm with the original's own
strings and numbers, and have the charge resolve with the original's costs
and consequences; the AI charges when the original's predicate says so;
every non-charge attack stays byte-identical to the Stage 10 baseline
(`--grind-unit` on both grind units); one ledger file replaces five.

## Decisions (brainstorm, 2026-09-10)

1. **Anchor = #25, read as the Charge order.** Every piece of the flow is
   pinned from the shards this brainstorm read (see "What is already pinned"
   below); no oracle session is needed. Size Medium: one notes opener, one
   pin task, two rules tasks, one shell task, one AI task, one folds task,
   close-out. #22, #28, the ZOC full-MP rule, the move-and-attack approach
   charge, #15/#17 and S10-3 stay filed (see Out of scope).
2. **Approach A — charge as an attack option.** The armed flag is transient
   shell UI state (the original's `DAT_004f4924` is a per-selection global,
   never saved, cleared by `input_ResetSelectionUiState` `0042af20` and by
   every ranged wrapper). Rules stay pure: a readiness number, a plan
   function mirroring `planManualRally`, and a charge option threaded into
   `resolveAttack`, which debits the pool at attack time exactly where
   `input_ApplyAttackCommand` (`0044d2b0:24-26`) does. Rejected: a committed
   pre-attack order with a persisted `BattleUnit` flag (diverges on debit
   timing and adds save touch points for nothing); a combat-conjunct-only
   port behind a dev flag (does not close #25).
3. **The AI charges.** Both original AI sites are real (`ai_DrlExecuteOrder`
   `00475b00:398-430` and `ai_DrlProcessOrderMessage` `00476e60:266-277`);
   the pin task (Task 2) decides which is live on the port's emitted order
   path and records the other. Ported as the last code task, after the human
   flow is playtested.
4. **The unit-zero pricing quirk is ported faithfully and disclosed.** The
   strength that prices the charge (`g_UnitDataTable[DAT_005f3168].strength`,
   `00464a70:54` and `0044d2b0:26`) reads a campaign-session BSS global
   (`0x5f3168`, in `.data`'s uninitialized tail beside `DAT_005f3160`/
   `DAT_005f3170`) that no code path writes — the only references are reads
   plus the save-session block's own read/write of the same zero. In every
   session it is roster unit 0's strength, not the charging unit's, and the
   `historyStat += rollCount` credit (`0044d2b0:27`) lands on that same unit.
   The port reproduces both; the pin records it as a quirk. (Owner offered
   the divergence, declined it: "Looks right, continue".)
5. **Arm-only gesture.** In the original the panel click arms when the
   panel's display flag is 1 (the default compact view, `0047ad20:53`) and
   disarms only when that flag is 2 (the expanded "Toggle Unit Data" view,
   `00478b00`), a view this port does not have (battlefield.md). So the port's
   click arms (idempotent), and the flag clears on a fresh selection, on a
   refused plan, on any attack by that unit, and on the half boundary.
   No invented disarm click.
6. **The modal-owner fold ships with the new modal (ledger S10-5).** The
   charge confirm is the sixth `BattleScreen` modal; Task 5 lands it through
   ONE owner list so the four touch points (member, `anyModalOpen`/tick gate,
   `handleEvent`, `render`) become one site, and ships a pixel render test
   for it (Stage 10 process rule 2).
7. **Ledger consolidation is the opener.** One file,
   `docs/superpowers/QUALITY-LEDGER.md`, holds every OPEN item from the
   Stage 7-10 plan ledgers (id, origin task, trigger condition, status).
   Closed items stay in their plan files as history. Every later brief in
   this stage quotes the open items for the files it touches; each stage's
   close-out moves new open items there.
8. **Folds:** #27 stopgap (mint with the outgoing leader's u6/u7/u8 floored
   at 1, labelled APPROXIMATION at the mint site) and #31 (pin the unseeded
   input in `ai_battle_e2e_test`'s 4-turn BULL1 case and assert the loop
   count). Both Small, one task.

## What is already pinned (brainstorm reads, 2026-09-10 — Task 2 re-verifies and records)

All from `re/export/decomp` shards unless noted; raw-PE reads marked.

- **Gesture.** `input_HandleUnitActionClick` (`00417d20:29-41`), the
  non-routed branch: `movePoints > 1` AND `UNITTYPE[type] + 0x58 != 0`
  (0-indexed column 12 = `Charge?`, docs/formats/spread.md's own offset
  map) → if the panel's display flag `(&DAT_005286c8)[panel*3] == 1`:
  `audio_PlayUnitSfx(unit, 4, 1)` (SOUNDFX action 4 = Charge, av.md) and
  `DAT_004f4924 = 1`; `== 2` → `= 0`; then `SendMessage(0x502)` (panel
  repaint). Reached from PC_UNIT1 `0047b6f0` (the same click Stage 10 Task 12
  ported for Rally) and, for the AI, by the `0x35d`/`0x35e` click codes.
- **Cursor/mode affordance.** `input_GetSelectedUnitMode` (`00417bc0`):
  mode 2 (charge cursor `0xcb2`) when not routed, MP >= 2, `Charge?`,
  class 1 or 5 or formation 1, enemies within 2 (infantry) / 4 (cavalry)
  via `ai_DrlCountEnemiesWithinRange`, supply >= 2, and MP > 9 (infantry
  column / cavalry) or > 6 (infantry line). Mode 1 = rally cursor.
- **Mode icon.** `ui_DrawUnitModeIcon` (`0049af00`): mode 1 → `DAT_004f2dd8`;
  mode 2 → `param_2==3 ? (armed ? DAT_004f2dd4 : DAT_004f2dd0) : (armed ?
  DAT_004f2de4 : DAT_004f2de0)`; else `DAT_004f2de8`. Sub-rects of the panel
  sheet `DAT_005815d0` (loader `004554b0:105-115`), all `0x4a x 0x19`:
  `de8` (0,0x133) none; `dd0` (0x4a,0x133) / `dd4` (0x94,0x133) charge
  off/on (param_2==3); `dd8` (0xde,0x133) rally; `de0` (0x4a,0x14d) /
  `de4` (0x94,0x14d) charge off/on (other); `ddc` (0xde,0x14d). The port's
  `BattleHud::drawUnitPanel` already reserves `layout.modeIcon` as a frame
  ("art still deferred"). Task 2 resolves `param_2==3` and which port sheet
  region carries these rows (the HUD samples SCRNPART.LBM today).
- **Attack click.** `input_HandleAttackClick` (`00416c10:186-247`): the
  built attack command's `payload[2] = DAT_004f4924 ? 3 : 2` for the melee
  (Range<=1) branch. The Range>1 wrappers (`0048e740:38-39`, `0048dee0:34-35`)
  force both `g_HthcfMode` and `DAT_004f4924` to 0 — a charge is melee-only.
- **Legality gate.** `combat_DrlCanWeAttack` (`00491260:66-84`): when
  `DAT_004f4924 != 0`, calls `combat_DrlCheckAttackMoraleAffordable`
  (`00464a70`, `param_4=1`, out-param = roll count); a nonzero return clears
  the flag and becomes the refusal code. Then `supply - DAT_004f4924 - 1 < 0`
  → code 6: a charge needs TWO supply. Refusal codes → strings via
  `FUN_00490330`: 1→40, 2→41, 3→42, 6→44, 7→39 (string_3.txt ids; slot→id
  from `0041a570:71-79`); code 5 = "modal already shown", plays SFX 4 only.
- **`combat_DrlCheckAttackMoraleAffordable` (`00464a70`)**, in order:
  `threshold = (class==5 && formation==0) ? 1.2 : 1.4`;
  `an = combat_DrlCalcAttackNumber(unit, targetHex, fromHex, 4, 0)`;
  `ready = FUN_00465100(unit, targetHex, fromHex)`;
  `ready < threshold - 0.3` (raw `.rdata` `_DAT_004ea1e0` = 0.3) → 7;
  `an > threshold` → 0 (no charge needed); `troopsInHex == 0` → 0;
  `effectiveStrength / troopsInHex > 6.0` (`_DAT_004ea2b8`) → 0;
  ladder `roll = 1..5` until `calcAttackNumber(..., 4, roll) > threshold`,
  none → 7; `cost = strength(DAT_005f3168) * roll / 5`;
  `pool[unit.side] < cost` → modal 0x66 (string 36, title `DAT_005e10ac` =
  382 NOTICE) → 5; `cost > 0` → confirm 0x70 (string 37 with `cost`, title
  `DAT_005e10c0` = 387 "Morale Boost Question") → IDYES: out = roll, return
  0; else 5; `cost == 0` → 7. `param_4` of `calcAttackNumber` is 4 here
  (direct, not the Rally path's 7 = indirect).
- **`FUN_00465100`** (charge readiness): `((stat7 * 4 + leaderBlock+0x6c) *
  g_FormulaAttackNumberFriendlyScale - abs(elev) * elev) *
  g_FormulaAttackNumberFinalScale`, `elev = targetHex.elevGrid -
  fromHex.elevGrid`; `leaderBlock+0x6c` = the u7 slot (av.tsv
  `combat_DrlBuildLeaderInfluenceBlock`).
- **Apply.** `input_ApplyAttackCommand` (`0044d2b0:22-28`): for
  `payload[2]==3`: `pool[g_CurrentPlayer] += strength(DAT_005f3168) *
  payload[8] / -5`; `g_UnitDataTable[DAT_005f3168].historyStat +=
  payload[8]`; `DAT_004f4924 = 1`; then `FUN_0048aba0(unit, hex, target, 3)`.
  `combat_DrlSetupCombatVariables` (`00495ea0:195`) copies the flag into
  `g_HthcfMode`; `0048aba0:42-43` sets both from `param_4 == 3`.
- **Combat.** `0048aba0:329`: the second-exchange block is forced when
  `DAT_00519e48 != 0 || (local_14 == 0 && g_HthcfMode == 0)`; i.e. skipped
  only when the defender stands (outcome 0), the hex stays occupied
  (`local_14 == 0`) AND HTHCF is on (combat.md "Build task landed", the
  corrected polarity; port `combat.cpp:2347` `secondExchangeFires`).
  ~~The rear-attack wrapper `0048c510` has no HTHCF conjunct.~~ **CORRECTION
  (Task 4 spec review, 2026-09-10, coordinator-verified at the shard):**
  `0048c510:330` carries the IDENTICAL conjunct (`local_10 == 0 &&
  g_HthcfMode == 0`; `:41-42` set both flags from `param_4 == 3`); the
  Stage 8 W3 "no conjunct" reading cited a later, unrelated `local_10`
  decision (`:683-698`). A charge skips the second exchange on melee AND
  rear dispatch, the attack-time debit applies to both (it precedes
  dispatch, `0044d2b0:22-30`), and the two-supply gate is keyed on the
  attacker's weapon Range <= 1 (only `combat_DrlCanWeAttack` carries it;
  `00416c10:29-40` routes Range>1 through `FUN_00490430`). combat.md's older
  ":3428 run ONLY in HTHCF mode" table note is the pre-correction reading;
  Task 2 reconciles it with a CORRECTION note.
- **Clips/voice.** av.md already pins the melee wrappers' Charge clip
  (`attacker, e70, 5`, unconditional per resolution) and the handtohand clip
  (`9`); the arm click's voice is SOUNDFX action 4. Task 2 records what the
  port already plays.
- **AI.** `00476e60:266-273`: when `FUN_004752d0(...) == 2` (Task 2 names
  it) and `FUN_004373d0(unit, targetHex) != 0`, `DAT_004f4924 = 1` before
  `input_HandleAttackClick`. `FUN_004373d0`: `supply < 4` → 0;
  `own = FUN_00465a20(unit)` (opponent-independent fire estimate, supply-0
  → 0, Range>1 scaled by `_DAT_004ea340`, mounted cavalry by
  `_DAT_004ea348`, cap 9999); `def = FUN_00465370(firstOccupant)`;
  `def < 1` → 1; mounted cavalry (class 5, formation 0) → 1;
  `own/def > 4.0` (`_DAT_004ea118`, raw) → 1; else 0. `00475b00:398-430`:
  for order types 6/7 on a `Charge?` unit, `FUN_00464a70(unit, target,
  currentHex, 0, &out)` (param_4=0: early checks only) nonzero AND
  `FUN_00465a20(groupLeader) * 0.96 < FUN_00465a20(unit)` → sends the panel
  click (`0x35d` Confederate / `0x35e` Union → `FUN_0047b6f0`). The confirm
  is auto-answered by `FUN_00477660` case 0x70: `DAT_004fd4cc < pool[0] >> 2`
  → Yes, where `DAT_004fd4cc` is the last computed cost (`0047b6f0:81`,
  `00463b40:29/57`) — Confederate slot only, ported as-is.
- **Strings** (string_3.txt): 36 block, 37 confirm (`%d`), 39 losing heart,
  40 no chance, 41 beat up, 42 no cartridges, 44 cartridges too low for a
  charge, 45 formation; titles 382 NOTICE, 387 Morale Boost Question.

## Tasks

### Task 1 — Ledger consolidation (opener, notes-only)

Create `docs/superpowers/QUALITY-LEDGER.md`. Walk the ledgers in
`docs/superpowers/plans/2026-07-15-stage7…`, `2026-07-25-stage8…`,
`2026-07-31-stage9…`, `2026-09-09-stage10…`; for every item still OPEN or
WATCH, one row: id, origin (plan file + task), the file(s) it names, the
trigger ("fold at the next touch of X"), status. Paid/closed items are NOT
copied. Add a one-line pointer at the bottom of each plan file's ledger
("open items now tracked in QUALITY-LEDGER.md as of 2026-09-10"). Add the
rule to the file header: implementer briefs quote the open rows for the
files they touch; close-out appends. Review: one spec-compliance pass
(every open item accounted for, no closed item copied).

### Task 2 — Charge RE pin (notes-only, spec-reviewed)

`re/notes/orders.md` gains "### 1b. Charge (Stage 11 Task 2 pin)" recording
everything under "What is already pinned" with raw-PE verification of: the
three constants (0.3, 6.0, 4.0), the string slot→id table, the mode-icon
sub-rects and their port sheet region, `param_2==3` in `ui_DrawUnitModeIcon`,
`DAT_005f3168`'s BSS/never-written status (objdump: reads at `44d347`,
`44d371`, `464be1`, `4759fa`; address pushes at `49e5a6`/`49ed1f` only),
which AI site is live for the port's emitted attack orders, and names for
`FUN_00465100` (→ `combat_DrlCalcChargeReadiness`), `FUN_00465a20`,
`FUN_00465370`, `FUN_004373d0`, `FUN_004752d0` (annotations rows, `probable`
where SHAPE-derived). combat.md: CORRECTION note on the ":3428" table
sentence; #25 comment posted with the pin summary. Ledger: none.

### Task 3 — Rules: charge readiness + `planCharge`

`engine/src/rules/combat.{h,cpp}`: `double chargeReadiness(state, unitIdx,
targetHexId, fromHexId, unitTypes, map)` per `FUN_00465100` (u7 via the
existing `leaderInfluenceValue` slot family; elevation from
`MapHex::elevGrid`, target minus from-hex, signed square). `engine/src/rules/
orders.{h,cpp}`: `enum class ChargeRefusal { kNone, kLosingHeart /*39: readiness
short, no roll clears, or cost == 0*/, kInsufficientMorale /*36; cost+pool*/,
kNotEnoughSupply /*44*/ }`, `struct ChargePlan { refusal; bool needsConfirm;
int rollsUsed; int cost; int pool; }`, `ChargePlan planCharge(state, unitIdx,
targetHexId, fromHexId, tables…)` implementing `00464a70`'s order exactly:
threshold; readiness gate (→ 39); the three "no charge needed" returns
(attack number above threshold, empty hex, troop ratio > 6.0) → `kNone`
with `rollsUsed = 0`, `cost = 0`, `needsConfirm = false` — the original
returns 0 with the flag STILL SET, so the attack proceeds as a FREE charge
(HTHCF on, payload[8] = 0), not as an ordinary attack; the ladder via
`calcAttackNumber(..., indirectFire=false, rallyRollBonus=roll)` (none
clears → 39); `cost = state.units[0].men * roll / 5` (the quirk, cited);
`cost == 0` → 39 (`00464a70:66`, the fall-through `return 7`); pool short →
36; else `kNone`, `needsConfirm = true`. The two-supply gate
(`00491260:83`, evaluated after the affordability call) → 44 in every
non-refused case, including the free charge. Pure; no RNG (calcAttackNumber
is deterministic). Tests (`engine/tests/charge_test.cpp`): mutation teeth on
the readiness formula (the `*4`, the signed square, the two scales), the
threshold selection (1.2 vs 1.4), each short-circuit, the ladder (a fixture
where roll 3 is the first to clear), the cost truncation, the supply rule.

### Task 4 — Rules: the charge option in `resolveAttack`

Fold `resolveAttack`'s trailing `(StackTargetChoice, int difficulty, int
timeOfDayBonus)` into `struct AttackOptions { StackTargetChoice choice;
int difficulty; int timeOfDayBonus; bool charge; int chargeRolls; }` (one
call-site sweep: shell, AI driver, grind, tests). When `charge`: refuse
(existing `OrderResult`-style rejection, string 44) unless `supply >= 2`;
supply CONSUMPTION stays the existing flat `supply -= 1` (`00491260:83` is a
gate, not a consumer; no second consumer was found this brainstorm — Task 2
re-verifies and, only if it finds one, the plan adds it as its own step);
`state.moralePool[attacker.side] += units[0].men * chargeRolls / -5` (integer,
truncating toward zero like the original's `idiv`) and `units[0].historyStat
+= chargeRolls` (the quirk, cited); `secondExchangeFires = melee/rear &&
!(charge && dispatch==kMelee && primaryDefenderOutcome==kNone && hex still
occupied)`. `AttackResult` gains `bool charged; int chargeCost;`. Rear
dispatch: ~~unaffected~~ **CORRECTED (T4 review): same skip and debit as melee.** Ranged dispatch with `charge` set: ignored (the
original clears the flag). Combat log: `CHARGE|` line beside `RALLY|`.
Tests: the skip fires only on the stand-fast case (three fixtures: stands
+ occupied → skipped; retreated → fires; destroyed/hex emptied → fires);
pool debit and historyStat credit land on unit 0; grind byte-identical
(`--grind-unit` both units, `--combat-log` diff empty) with `charge=false`.

### Task 5 — Shell: gesture, icon, refusals, confirm, replay (+ S10-5 fold)

`battle_screen_input.{h,cpp}`: `std::array<bool,2> chargeArmed_` (per side),
`armCharge(currentSide)` from the panel click when the panel's unit is not
routed, `mp > 1`, and `Charge?` != 0 (`findColumn(unitTypes, "Charge?")`);
plays `playUnitVoice(unit, SoundFxAction::kCharge)`; idempotent. Cleared in
`hud_.noteSelection`'s callers (all four sites → one helper), after any
attack by the side's unit, on plan refusal, and at `beginHalf`. `issueAttackOrderWithChoice`:
when armed and the dispatch is melee (Range<=1), compute the approach hex
the existing move-and-attack path will use, call `planCharge(..., fromHex)`;
a refusal → `showNotice` with the pinned string (36 with cost/pool, 39, 44),
flag cleared; `!needsConfirm` (the free charge) → issue at once with
`AttackOptions{charge=true, chargeRolls=0}`, no modal; else stash
`PendingChargeAttack{unitIdx, toHexId, plan}` and return the same synthetic
placeholder the stack-choice defer uses. `BattleScreen`: the confirm modal
(string 37 formatted with cost; title 387 folded into the body per the
Rally precedent) opens via the NEW single modal-owner list — `struct
ModalSlot`/`std::array` or an `activeModal_` + purpose enum, implementer's
call within the S10-5 brief: member, `anyModalOpen()`, `handleEvent`
routing and `render` become one site for all six modals (turn, resupply,
confirm, stackChoice, rally, charge). Yes → `resolvePendingChargeAttack()`
→ `issueAttackOrderWithChoice` with `AttackOptions{charge=true,
chargeRolls=plan.rollsUsed}`; No → flag cleared, nothing else.
`battle_hud.cpp`: `drawUnitPanel` draws the mode icon from the pinned
sub-rects (Task 2's sheet region), selecting by the port's own
`selectedUnitMode(unit)` port of `00417bc0` (mode 0/1/2) and the armed flag,
with `param_2==3` per Task 2. Tests (`battle_screen_test.cpp` / a new
`charge_screen_test.cpp` if the former passes 5200 lines): arm → icon
state; clear on reselect; refusal notices (three); confirm opens with the
formatted cost; Yes replays with the option and the pool moves; No leaves
the state untouched; the modal-owner list renders every modal (pixel test
via the WoodStyle palette-63 method for the charge modal, plus the existing
rally render test still green). Live check: Quartz calibration
(`screenX = frame.x + lx*2`, `screenY = frame.y + 31 + ly*2`) on a fixture
with an eligible infantry unit adjacent to an enemy; the app is launched only
when the owner says ready (rule 3).

### Task 6 — AI charge (Small)

`ai_turn_driver.cpp` (or `ai_planner` if the pin says the predicate belongs
at emission): before each melee attack order for a `Charge?` unit, run the
ported `FUN_004373d0` predicate (`aiShouldCharge(state, unitIdx, targetHex,
…)`, using the port's `fireEstimateBaseTerm` family for `FUN_00465a20`/
`FUN_00465370` — Task 2 maps them; if either has no port counterpart, port
it as its own small function, no approximation); when true, call
`planCharge` and auto-answer per `FUN_00477660` case 0x70 (`plan.cost <
state.moralePool[0] >> 2`, Confederate slot, cited quirk) → issue with the
charge option; else ordinary attack. Tests: `ai_battle_e2e_test.cpp` case
where a strong AI infantry brigade adjacent to a weak defender charges (pool
moves, `CHARGE|` logged), and one where supply 3 blocks it. Assertion-count
determinism ×3.

### Task 7 — Folds: #27 stopgap, #31 drift

#27: `selectAndReplaceLeader`'s mint copies the outgoing leader's u6/u7/u8,
each floored at 1 (APPROXIMATION label at the site; comment cites the
[1,99] clamp in `combat_DrlBuildLeaderInfluenceBlock`), test: a minted
leader under the rest/dig-in cap no longer caps to 1. #31: find the input
the 4-turn BULL1 corpus case does not seed (reinforcement arrival in the AI
halves), pin it, assert the loop count; GH #31 closed with the cause.

### Task 8 — Close-out

Self-audit (markers, ledger check against QUALITY-LEDGER.md, determinism
3× serial + 3× `-j8`, stale-note sweep: #25 text, orders.md 1b, combat.md
CORRECTION, av.md clip table, battle_hud.h's Charge-sound comment), all
commits carry trailers, PR.

## Binding names

`chargeReadiness`, `ChargeRefusal`, `ChargePlan`, `planCharge`,
`AttackOptions` (with `charge`, `chargeRolls`), `ChargePlan::needsConfirm`, `AttackResult::charged`/
`chargeCost`, `chargeArmed_`/`armCharge`, `PendingChargeAttack`/
`resolvePendingChargeAttack`, `selectedUnitMode`, `aiShouldCharge`,
`kChargeInsufficientMoraleText` (36), `kChargeConfirmFormat` (37),
`kChargeLosingHeartText` (39), `kChargeNotEnoughSupplyText` (44),
combat-log tag `CHARGE|`.

## Testing and checkpoints

- Every rules task: grind byte-identical (both grind units) + mutation teeth.
- Every shell modal: state test + pixel render test (rule 2).
- **Checkpoint A** (after Task 5): owner playtest — arm, icon, refusals,
  confirm, charge resolution, and the disarm-by-reselect feel.
- **Checkpoint B** (after Task 7): owner ratifies; Task 8 runs.

## Out of scope (filed)

#22 firePower param_6 (own stage), #28 .SAV import, the ZOC full-MP rule
and the move-and-attack approach charge (orders.md STATIC PIN follow-ups
(c)/(d)), #15/#17, S10-3 (movement.cpp split — fires at the next growth
touch), the expanded "Toggle Unit Data" panel view (the original's only
disarm path), the charge cursor shape (`0xcb2`; the port's cursor is a
placeholder pair).

## Process (carried, binding)

Fable coordinates only; sonnet subagents; fresh implementer per task;
TWO-STAGE review per code batch; commit per task with explicit adds; PR at
the end, owner squash-merges. Every brief: "never delete files you didn't
create; Andy's untracked files are inviolate." Stage 10 rules: (1) worktrees
build in their OWN build dir with their OWN `_deps`; (2) every new modal
gets a pixel render test; (3) Quartz calibration as above, app launched only
when the owner says ready.
