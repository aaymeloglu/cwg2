#pragma once

#include <array>
#include <optional>
#include <string>

#include "gamedata/game_set.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules/rout_flight.h"
#include "rules/rule_tables.h"
#include "rules/stat_roller.h"  // StatRollInputs

namespace cwg2 {

// Formation/dig-in/rest/supply-pool orders (Stage 6 Task 8.5, plan's own
// "Task 8.5: Formation + supply orders" brief). Lives alongside movement.h
// rather than folded into it (the plan left this an implementer's call) --
// three genuinely distinct order KINDS share this one file because they
// share the same MP-cost mechanism (TerrFxRow's Form/DigIn/Rest columns,
// terrainEffectSum, movement.h) and the same supply-pool arithmetic; a
// fourth order (move) already has its own file and doesn't need to move.

// ---- Formation ----

// state_ApplyFormationChange (0045dc00, orders.md §3b): flips
// BattleUnit::formation (a 2-way boolean: infantry line/march, cavalry
// mounted/dismounted -- orders.md's own "class flavoring" note, folded
// entirely into this one storage bit rather than a separate code path per
// class). Gates:
//   - capability: unitTypes' own "Form Change" column (spread.md's
//     UNITTYPE.TXT layout, record +0x4c per orders.md's citation) must be
//     nonzero for this unit's type, else a rejection (no MP spent, no
//     state change) -- e.g. artillery/naval classes that can't reform.
//   - MP cost: TerrFxRow's own "Form" column (terrfx.h's own citation:
//     lines up with Move's own +0x10 at the next 4-byte stride, +0x14,
//     matching orders.md's "state_BuildTerrainEffects's own +0x14 field"
//     pin) at the unit's CURRENT hex, CURRENT class, and CURRENT (pre-
//     toggle) formation -- resolved via movement.h's shared
//     terrainEffectSum, same tier-1-direct/tier-2-sum resolution moveCost
//     uses. This settles the plan's own open question (the observed
//     13->10->6->0 MP trajectory): it is exactly this field, read three
//     times as terrain context and MP remaining changed between toggles,
//     per orders.md's own explanation -- NOT a special-cased decreasing-
//     cost rule. A cost that exceeds the unit's remaining MP rejects the
//     order (no partial toggle, matching the terrain-cost gate's own
//     "0 < cost <= mp" shape movement.cpp's flood-fill already applies).
// On success: formation flips, MP decrements by the resolved cost and
// collapses a remainder of 1 to 0 (0045dc00, Stage 13 T1 pin), the
// move-range shading is left for the CALLER to recompute (orders.md §3b:
// "recomputes the move range" -- battle_screen.cpp's own
// recomputeMoveRange(), already wired for every other selection/move
// event, Task 8; this function stays screen-agnostic). FP coupling
// (orders.md: "on success, calls two stat-effect appliers... discriminant
// 2" -- gameplay.md §8's "FP DROPPED by 1 per toggle" observation) is NOT
// applied here: FP is a LIVE fire-estimate read (combat_FireEstimateForOwn/
// EnemyUnit, battlefield.md/orders.md §6), not a stored per-unit stat --
// Task 11's fire-estimate formula is the one place that needs to make its
// own read sensitive to `formation`, not a write this function should
// perform (verified against orders.md's own citation: the appliers'
// interiors were a bounded dead end, never confirmed to write a NAMED FP
// stat field at all).
// Undoable (gameplay.md §5: "Formation changes are also undoable", orders.md
// §4's own citation: the toggle clears the SAME undo-bit the move order
// does) -- pushes an UndoEntry when `undo` is non-null, exactly like
// executeMove. Does NOT clear the undo stack (only dig-in/rest do that).
// `fatigue` (Stage 8 W3; Stage 16 T2b required): the formation-change fatigue
// decrement (`combat::applyTerrainStatDamage`, `TerrainDamageClass::kFormFatigue`
// -- TERRFX O-Form/H-Form, UNSCALED, severityClass 2, re/notes/combat.md's Stage 8
// W3 section) applied once the gates pass, BEFORE the formation flips, so it reads
// the pre-change formation's row (45de0a/45de15 precede the flip at 45de30), and
// after the undo snapshot (so an undo restores stat7/8 along with formation/mp/dugIn).
// Every successful change pays it: 0045dc00 runs the kind-2 pair unconditionally
// after the MP debit (45de0a/45de15) and is the one writer for
// the human toggle and the attack-time reform alike (44cf29, the 'F' handler).
// After the pair, still before the flip, it refreshes stat9 (00467860 at 45de1e, stored
// at 45de26..45de2c; refreshUnitMorale), which an undo restores too (Stage 16 T2c).
OrderResult applyFormationToggle(BattleState& state, int unitIdx, const RuleTables& tables, UndoStack* undo,
                                 const StatRollInputs& fatigue);
// The pre-check 0045d9c0 (no mutation); `costOut` gets the Form cost when it passes. Its silent twin
// 0045db30 refuses a routed unit (45db58, #306), then applies applyFormationToggle's own gates: no Form
// Change, a Form cost unresolved or below 1, or above MP. The Formation button and the human toggle
// (issueFormationToggle) ask it, ButtonBar1's repaint picks the icon with it (4bb485), and so does the AI's
// chain. applyFormationToggle itself (0045dc00) has no routed test, so the attack-time reform
// (prepareAttackFormation) still reforms a routed unit.
OrderResult checkFormationToggle(const BattleState& state, int unitIdx, const RuleTables& tables,
                                 int* costOut = nullptr);

// Pure cost half of applyFormationToggle (Wave 6 Task C, attack-eligibility
// centralization): the SAME "Form" terrainEffectSum resolution
// applyFormationToggle itself gates on above, keyed off HYPOTHETICAL fields
// (hexId/formation/unitTypeIdx) rather than a live state.units[idx] -- lets a
// caller ask "what would reforming cost a unit of this type, in this
// formation, standing on this hex" without a live BattleUnit to read (e.g. a
// move-flood probe hex the unit hasn't actually moved to -- combat_eligibility.h's own
// attackEligibilityFrom citation is the reason this exists). applyFormationToggle
// is now a thin wrapper over this: reads the SAME resolved/total<1/total>mp
// gates it always has, then performs the actual mutation on success -- byte-
// identical behavior, the cost math just no longer lives inline there.
struct FormationToggleCost {
    bool resolved = false;
    int total = 0;
};
FormationToggleCost computeFormationToggleCost(int hexId, int formation, int unitTypeIdx,
                                               const SpreadTable& unitTypes, const ScenarioMap& map,
                                               const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                               const TransFxTable& transFx);

// Capability predicate: whether this unit's TYPE may change formation at all --
// UNITTYPE.TXT's own "Form Change" column (record +0x4c, orders.md §3b). Shared
// by applyFormationToggle's own capability gate and prepareAttackFormation below
// (input_HandleAttackClick's own `unitType+0x4c != 0` half of the auto-change
// gate), so the two read the SAME column the SAME way.
bool unitCanChangeFormation(const BattleUnit& unit, const SpreadTable& unitTypes);

// Attack-time auto-formation-change (input_HandleAttackClick, FUN_00416c10:128-153,
// corroborated by the MP-budget helper FUN_00491760 which force-sets the same
// unit set to formation 1). On a melee attack click the ORIGINAL auto-issues a
// formation-change-to-1 ('F') command BEFORE the attack ('A') command for an
// attacker that is: NON-CAVALRY (class != 5), MELEE-range (equipped weapon
// "Range" <= 1), CAN change formation (unitCanChangeFormation), and is NOT
// already in formation 1 (line/deployed for infantry, unlimbered for the melee
// classes). It NEVER rejects an attack on formation grounds; its ONLY
// formation-driven block is an unaffordable form-toggle MP cost, which the
// original surfaces as the ordinary "no chance of attacking ... at this range"
// rejection (FUN_00491760 -> combat_DrlCanWeAttack returns 1). Cavalry attacks
// mounted OR dismounted (exempt); ranged/artillery (Range > 1) take a DIFFERENT
// click-handler branch (FUN_00490430) that does not auto-change here.
//
// This mirrors that exactly: when the auto-change APPLIES it charges the
// TerrFxRow "Form" MP cost (reusing applyFormationToggle) and flips formation to
// 1 in place, then returns {true, ""}. When the auto-change is a no-op (cavalry,
// ranged, already formation 1, or can't-change) it returns {true, ""} and
// touches nothing. It returns {false, reason} ONLY when the change is required
// but unaffordable -- the caller must then refuse the attack. `undo` is
// intentionally omitted: an attack is non-undoable (gameplay.md §5, resolveAttack
// clears the stack), so the auto-change never stacks its own undo entry.
// `fatigue` (Stage 8 W3): the reform's formation-fatigue inputs, forwarded to
// applyFormationToggle (the attack's difficulty, boost and decrement log).
OrderResult prepareAttackFormation(BattleState& state, int attackerIdx, const RuleTables& tables,
                                   const StatRollInputs& fatigue);

// Pure half of prepareAttackFormation (Wave 6 Task C): the SAME exemption
// ladder (Range>1 / cavalry / already-formation-1-or-can't-reform) and the
// SAME reform-affordability gate (via computeFormationToggleCost above), but
// over HYPOTHETICAL fields, so a caller can preview "would this attacker,
// standing at hexId with mp MP left, need to reform here, and can it afford
// to" for a hex it hasn't actually moved to yet -- combat_eligibility.h's own
// attackEligibilityFrom citation is the reason this exists (the attackable-
// shading overlay's per-move-flood-hex probe). `needsReform` distinguishes
// "exempt, or already settled -- cost 0, resultFormation unchanged" from "a
// reform is genuinely due here"; prepareAttackFormation itself only invokes
// the mutating applyFormationToggle when needsReform is true, so ITS OWN
// behavior (including the single collapsed failure reason string it has
// always returned) is unchanged by this split.
struct AttackFormationPreview {
    bool ok = true;
    bool needsReform = false;
    std::string reason;
    int cost = 0;
    int resultFormation = 0;
    int resultMp = 0; // supplied MP when exempt; mpAfterDebit after affordable reform
};
AttackFormationPreview computeAttackFormationPreview(int hexId, int formation, int mp, int unitTypeIdx,
                                                      int weaponIdx, const SpreadTable& unitTypes,
                                                      const SpreadTable& weapons, const ScenarioMap& map,
                                                      const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                                      const TransFxTable& transFx);

// ---- Supply ----

// The resupply ladder's five rungs (orders.md §3c's own "magic constants
// 0x410/0x414" -- ui_ConsumeSupplyPool's own tier encoding, confirmed by
// reading FUN_004bd870/004bda70's literal switch cases this task's own
// research pass decoded: 0x410=Over, 0x411=Full, 0x412=Half, 0x413=Qrtr,
// 0x414=No). Declared in this numeric order (kOver first) to match the
// original's own encoding, NOT the UI's top-to-bottom reading order
// (gameplay.md's own capture lists Over/Full/Half/Qrtr/No top-to-bottom,
// same order).
enum class SupplyTier { kOver, kFull, kHalf, kQrtr, kNo };

// WEAPON.TXT's own "Full Supply" (a unit's own SP CAPACITY -- corpus-
// verified this task against BULL1.UDT+WEAPON.TXT by hand: unit 2006
// "Boone's Sharpshooters"' weapon 601 carries Full Supply=8, EXACTLY
// matching that unit's own `.UDT` field-14/BattleUnit::supply initial value
// of 8 from the SAME row combat.md's Dyntrace section independently
// dumped; unit 1013 "Radford's CavBde"'s weapon 252 carries Full Supply=10,
// again exactly matching its own dumped initial supply -- upgrades
// udt.md/combat.md's own "same RANGE as WEAPON.TXT's Full Supply column"
// framing to an exact per-unit source, not just a coincidental range
// match) and "Supply Cost" (the per-supply-point pool-cost multiplier this
// task's own read of FUN_004bd870 -- see resupplyLadder's own citation --
// resolves the ladder's displayed cost numbers against, e.g. gameplay.md's
// "Full Supply - 157"/"Full Supply - 200" observations).
struct WeaponSupplyInfo {
    int fullSupply = 0;  // WEAPON.TXT "Full Supply" column
    int supplyCost = 0;  // WEAPON.TXT "Supply Cost" column
};

// Resolves `unit.weaponIdx`'s own row in `weapons` (SPREAD/WEAPON.TXT,
// loaded generically via loadSpreadTable -- no dedicated typed table exists
// for it yet, matching unitTypes' own generic-SpreadTable use throughout
// rules/). {0,0} for an unresolved weapon index (never invents a number).
WeaponSupplyInfo weaponSupplyInfo(const BattleUnit& unit, const SpreadTable& weapons);

// One resupply-ladder rung's live preview: what selecting `tier` would
// actually cost and produce RIGHT NOW for `unit`, mirroring the modal's own
// per-row display (gameplay.md §4's `36-resupply-modal.png`: "Full Supply -
// 157" / "Half Supply - 0" / ...). `available` is false only for kOver when
// the unit isn't already at (or past) full capacity -- the UI's own "Over
// Supply - Full Supply required" wording (the ORIGINAL auto-downgrades an
// Over request to Full internally when not yet at capacity, per this task's
// own read of FUN_004bd870/004bda70's `iVar1<iVar2 && param_2==0x410 ->
// iVar5=0x411` branch -- this port instead marks the option unavailable
// rather than silently substituting a different tier's numbers under the
// Over label, a UI-clarity judgment call cited here since it's a deliberate
// divergence from the literal auto-downgrade).
struct SupplyTierOption {
    SupplyTier tier = SupplyTier::kNo;
    int newSupply = 0;  // the unit's OWN small supply counter after applying
    int cost = 0;        // pool points this tier would cost right now
    bool available = true;
};

// All five rungs' live preview for `unit`, in kOver..kNo order (matching
// gameplay.md's own capture order). Every rung runs the SAME
// friendly-neighbor-congestion gate (see the .cpp's own citation on
// FUN_00415960: 3+ same-side neighbors force No Supply regardless of the
// nominal tier requested; exactly 2 cap any Over/Full request down to Half)
// -- so, matching the original's own (slightly surprising but real, per
// this task's read of the decompiled switch) behavior, a congested unit's
// "Full Supply" row may show HALF's numbers rather than being marked
// unavailable; this is not a bug in this port, it reproduces the original.
std::array<SupplyTierOption, 5> resupplyLadder(const BattleState& state, const BattleUnit& unit,
                                               const ScenarioMap& map, const WeaponSupplyInfo& weapon);

// input_ApplyDigInCommand ('D', 0044cda0) -> ui_ApplyDigInEffects (004bc690,
// orders.md §3c): gated by checkDigIn (below; 0044cda0 asks 004bb9d0 before
// applying, and a refusal changes nothing). On success: the SHARED rest/dig-in stat buff
// (applyRestDigInStatBuff, discriminant dig-in=1: the fixed f(N, p) recovery
// on stat7/stat8 from the O-digin/H-digin TERRFX columns, then a stat9
// fire-estimate recompute -- Stage 6 Task 15, orders.md §9's own
// now-RESOLVED "Per-unit dig-in/rest stat effects" dead-end), `dugIn` set,
// `mp` zeroed (gameplay.md §4: "ENDS the unit's movement"), and a resupply
// at `tier` (004bc690 hands its tier to ui_ConsumeSupplyPool 004bdc60, which
// does nothing for 0x414 = kNo). The tier comes from the command: the Dig In
// button asks the ladder (resupplyLadderAsked) or takes kNo; the AI passes
// 0x411 = kFull (00476e60 476f22). CLEARS the undo stack on success (gameplay.md §5: "Dig in and resupply...
// CLEAR the undo stack"), never pushes an entry (dig-in is not itself
// undoable). The recovery is 00466b80's fixed f(N, p) (stat_roller.h): no stream draws.
// `rolls`: the player's difficulty and the turn's day-phase boost (no log: rest
// and dig-in print no DEC| line).
OrderResult applyDigIn(BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                       const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                       const SpreadTable& weapons, SupplyTier tier, const StatRollInputs& rolls, UndoStack* undo);
// applyDigIn's gate alone (no mutation): 004bb9d0. Refused when routed, already dug in, on terrain
// whose Dig In? is 0, at MP 0, or with MP short of the type's full MP. The Dig In button asks it before
// its feedback (004bad20's pre-check), the AI before it submits (00476e60 case 4, 476f16), and the 'D'
// handler again before applying (0044cda0). The refusal is silent: the reason is for tests and logs.
OrderResult checkDigIn(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                       const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx);
// checkDigIn's terrain test alone, for `unit` as if in `formation`: the Dig In? column folded over every
// row of its hex (00414c40 record +0x20, all rows nonzero). The AI's Dig In fallback asks it for the other
// formation (00476e60 case 4, 47700a..47709b, on a copy of the unit with +0xb0 flipped).
bool terrainAllowsDigIn(const BattleUnit& unit, int formation, const SpreadTable& unitTypes, const ScenarioMap& map,
                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx);
// applyRest's gate alone (no mutation): 004bb500 / its silent twin 004bb690. Refused when routed, on
// terrain whose Rest is 0, at MP 0, or with MP short of the type's full MP. Asked by the Rest button
// (004bad20), the AI (00476e60 case 5, 47717b) and the 'R' handler (0044cbf0, which the idle-unit
// auto-rest sweep's commands also reach). Silent, as checkDigIn.
OrderResult checkRest(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                      const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx);

// input_ApplyRestCommand ('R', 0044cbf0) -> ui_ApplyRestEffects (004bb760,
// orders.md §3c): gated by checkRest (below); same MP-zeroing effect, same SHARED
// stat buff (applyRestDigInStatBuff, discriminant rest=0: the fixed f(N, p)
// recovery on stat7/stat8 from the O-Rest/H-Rest TERRFX columns, then a stat9
// fire-estimate recompute -- Stage 6 Task 15), same undo-CLEARING contract --
// but `chosenTier` comes from the command: the ladder pick (gameplay.md's
// `36-resupply-modal.png`) when resupplyLadderAsked, else kNo; the AI and the
// idle-unit sweep pass their own. Rejected (no state change) if the resolved cost for
// the chosen tier (after the SAME friendly-neighbor/pool-affordability
// gates resupplyLadder's own preview already reflects) exceeds
// `state.supplyPool[unit.side]` -- orders.md's own "insufficient pool"
// residual, resolved here as a hard refusal rather than a partial/clamped
// fill (no evidence either way in the decompiled read; a hard refusal is
// the same conservative "never silently do less than requested" posture
// executeMove's own insufficient-MP gate already uses elsewhere in this
// codebase). The stat buff runs ONLY on the affordable path (a refused rest
// changes nothing, including stats). `rolls` as applyDigIn above.
OrderResult applyRest(BattleState& state, int unitIdx, const SpreadTable& unitTypes, const ScenarioMap& map,
                      const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                      const SpreadTable& weapons, SupplyTier chosenTier, const StatRollInputs& rolls,
                      UndoStack* undo);

// Whether the Dig In and Rest buttons ask the "Enter amount to resupply" ladder (004bc7c0 with -1) for
// `unit`: when its supply is below the weapon's Full Supply + 2 (004bad20 4baf75..4bafa8 and
// 4bb11c..4bb145: `tier = 0x414; if (weapon+0x68 + 2 > unit+0x9c) tier = 004bc7c0(...)`). Otherwise the
// order takes tier No (0x414) without asking. The AI never asks (it passes 0x411).
bool resupplyLadderAsked(const BattleUnit& unit, const WeaponSupplyInfo& weapon);

// The rest/dig-in leader/strength cap (FUN_00466640; orders.cpp's
// applyRestDigInCap carries the RE trail): clamp(round(leaderU7 *
// ((origMen-men)*0.5+men)/men * 1.4), 1, 99). ui_DrawUnitStatBlockExpanded
// (0049c5e0) recomputes the same value to underline a stat sitting at it
// (re/notes/unit-panel-strip.md "Underlines"), and so does the Armory's expanded
// block (004ceb10) over the org record. nullopt when men <= 0 (no cap).
// The weights: 0.5 is g_FormulaSeverityCap (004ea268) in the battle and its own copy
// 004ea7d8 in the Armory; 1.4 is 004ea300 / 004ea7e0 (raw-PE-verified, Stage 9 Task 10;
// pins-armory-paint.md §7.2).
inline constexpr double kRestCapLossWeight = 0.5;
inline constexpr double kRestCapScale = 1.4;
std::optional<int> restCap(int leaderU7, int origMen, int men);
std::optional<int> restDigInCap(const BattleState& state, const BattleUnit& unit);

// One end-turn bulk-resupply pass's outcome, for the caller to report (the
// bulk modal has no per-unit feedback to show, unlike the per-unit orders'
// own OrderResult -- battle_screen.cpp only needs a count).
struct BulkResupplyResult {
    int unitsResupplied = 0;
    int totalCost = 0;
};

// input_ApplyEndTurnCommand's own bulk-resupply modal (gameplay.md §6:
// "Enter amount to resupply all units that did not move this turn"),
// applied to every `side` unit with `movedThisHalf == false` (combat.md's
// Dyntrace 2026-07-11 "End-turn bulk resupply" section -- CONFIRMED
// empirically that unmoved/unattacked units are exactly the eligible set;
// BattleUnit::movedThisHalf is this port's own bookkeeping flag for that
// same observed gate, battle_state.h's own citation). Applies the SAME
// per-unit supply-pool arithmetic applyRest uses (one call per eligible
// unit, same friendly-neighbor gate, same weapon-derived cost), refusing
// (skipping, not aborting the whole pass) any single unit whose cost would
// exceed the REMAINING pool at the point it's considered -- units are
// processed in `state.units` order, so which units get funded when the
// pool runs out mid-pass is a port-side ordering choice, not a pinned rule
// (the exact original loop over `g_MoveOrderQueue` was never isolated,
// orders.md's own "bounded dead end" framing). Called by battle_screen.cpp
// BEFORE TurnController::endHalf() (the plan's own Task 7 TODO, now
// resolved) -- does NOT touch `movedThisHalf` itself (turn.cpp's own
// resetUnitsForNewTurn owns clearing it at the NEXT half-start).
BulkResupplyResult endTurnBulkResupply(BattleState& state, int side, const ScenarioMap& map,
                                       const SpreadTable& weapons, SupplyTier chosenTier);

// The bulk modal's own ladder preview (gameplay.md §6's `48-…png`: ONE set
// of five rung numbers covering "all units that did not move this turn",
// not a per-unit preview -- unlike the per-unit rest modal, gameplay.md
// never named which specific unit's numbers the bulk modal shows, and the
// exact original aggregation rule was not isolated this pass (same
// "bounded dead end" as endTurnBulkResupply's own loop). This port's own
// reading: SUM each eligible unit's own per-tier cost -- "Full Supply -
// 200" previews as "what the whole side would spend choosing Full for
// everyone" -- a defensible, cited interim rather than an arbitrary single-
// unit sample. `newSupply` in the returned options is meaningless for an
// aggregate (no single unit) and left at 0.
std::array<SupplyTierOption, 5> aggregateResupplyLadder(const BattleState& state, int side,
                                                         const ScenarioMap& map, const SpreadTable& weapons);

// ---- Half-boundary sweeps (Stage 8 W3, orders.md §5d) ----

// `ui_SweepIdleUnitsForAutoRest` (`004c00b0`): the idle-unit auto-rest sweep,
// called by `state_AdvanceTurnCampaign` BEFORE the phase flip, for the
// ENDING side. NOT a separate bulk formula -- the game auto-issues each
// qualifying idle unit's own manual Rest-and-Resupply command
// (`applyRest`'s existing fixed-roller stat-buff + supply-pool chain, reused
// here UNCHANGED), so the only new logic is the qualification predicate,
// an AND of ALL of (orders.md §5d, raw-disasm-verified conjunct order,
// spec-review fix round -- an earlier draft wrongly rendered the last two
// as OR):
//   - `side` matches the ending side (the caller's own `side` param).
//   - `outcomeCode == 0` (active -- not routed/killed/destroyed).
//   - `mp == UNITTYPE[unitTypeIdx].MP` (the unit's own full move allotment,
//     the SAME "MP" column `turn.cpp`'s own `resetUnitsForNewTurn` reads --
//     untouched this half, i.e. it neither moved, attacked, rested, nor dug
//     in: each of those order appliers zeroes `mp` at its own tail).
//   - `arrivalTurn == 0` (already on-board, not a pending reinforcement).
// The original ANDs this last conjunct with `(g_NetPlayerCount<2 ||
// g_AiAutoPlay==0)` -- a networked-game-only gate this port never models
// (no network play exists here), so that disjunct is always true in every
// game this port can represent and is correctly omitted rather than
// silently dropped (it would never evaluate false anyway).
// `tier` is the ladder amount to apply (orders.md §5d: `DAT_005154d4`, the
// player's own choice in the end-turn bulk-resupply modal for a human side;
// the caller's own citation covers the AI-autoplay default). `rolls` threads
// straight to the reused `applyRest`/`applyRestDigInStatBuff` stat-buff chain.
struct IdleAutoRestResult {
    int unitsRested = 0;
};
IdleAutoRestResult sweepIdleUnitsForAutoRest(BattleState& state, int side, const SpreadTable& unitTypes,
                                            const SpreadTable& weapons, const ScenarioMap& map,
                                            const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                            const TransFxTable& transFx, SupplyTier tier,
                                            const StatRollInputs& rolls);

// `combat_DrlSweepRoutedUnitsForRally` (`00497f60`): the routed-unit rally/
// settle sweep, called by `state_AdvanceTurnCampaign` AFTER the phase flip,
// for the NEW (incoming) side, immediately before that side's own
// arrival/reset pass. Walks every unit of `side` with `outcomeCode == 2`
// (routed) and, for each: applies the terrain settle bonus
// (`combat_DrlApplyRestSettlingHealthRecover`/`OrgRecover`, 00466e40/
// 00466ff0 -- the SAME O-Rest/H-Rest TERRFX columns/shared roller `applyRest`
// uses, mode kAdd, but a DIFFERENT, smaller mechanism scoped to routed units
// only, no supply-pool/legality-gate/mp-zero side effects), THEN attempts
// ONE rally roll via `rules::attemptRally` (combat.h) -- success clears
// `outcomeCode` to 0 and the flee mode (GH issue #20's own manual-Rally-mechanism
// reset, auto-fired here instead of player-clicked); failure runs
// `combat_DrlExecuteRetreatOrSurrender` (00497760, executeRoutFlight) with mode 0
// outside any attack: the flight, or one of its two removals.
// The walk is in roster order (rosterIndex), and a unit either removal deletes makes the walk
// skip the next roster record, as 00497f60's loop does after 0046c670 shifts the roster down (#84).
struct RoutedRallyResult {
    int rallied = 0;
    int forcedRetreat = 0;  // failed rallies: each ran 00497760
    int destroyed = 0;      // of those, the early deletes and no-path removals
    // A destroy left the swept side with no living unit (#83): the battle ends.
    bool sideEliminated = false;
    // 00497760's notices raised by the sweep, in roster order (Stage 44, #45).
    std::vector<RoutNotice> routNotices;
    // One entry per 00497760 call, in call order (presentation).
    std::vector<RoutFlight> routFlights;
};
RoutedRallyResult sweepRoutedUnitsForRally(BattleState& state, int side, const SpreadTable& unitTypes,
                                           const SpreadTable& weapons, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx, const StatRollInputs& rolls);

// ---- Manual Rally (Stage 10 Task 11, orders.md "1a. Manual Rally") ----
//
// input_HandleUnitActionClick's (00417d20) outcomeCode==2 top-level branch --
// the player-driven, UI-clicked Rally action on a routed unit, distinct from
// sweepRoutedUnitsForRally's automatic per-half-start attempt above (which
// keeps its existing zero-cost, single-roll, no-modal behavior unchanged).
// Split into a pure `planManualRally` (preconditions + both roll ladders,
// NO state mutation -- lets the shell show the refusal notice or the
// confirm modal before anything happens) and a `commitManualRally` (applies
// the 'Y'/'B' apply-handler effects once the player answers the confirm
// modal's Yes) -- Task 12's own shell click handler is the intended caller
// of both, in that order.
//
// Five binding UI strings (re/export-resources/string_13.txt ids 199/201/
// 202/203/204, RE-notes' own citation has the exact modal/title-id pairing
// Task 12 needs) live here as the ONE place both layers reach for them,
// following movement.h's own kRoutedMoveRefusal newline-collapse
// convention: a continuation line that already starts with a space in the
// raw resource collapses into the same line (the space was already there);
// a continuation line with NO leading space is a deliberate paragraph break
// and keeps a literal "\n".
inline constexpr const char* kRallyNotEnoughMpText =
    "Sir, you already tried that once.\nThe men just will not do it.";
inline constexpr const char* kRallyInsufficientMoraleFormat =
    "%d Army morale points are needed.  You have %d.\nUnable to rally";
inline constexpr const char* kRallyConfirmSuccessFormat =
    "You might talk them into reforming, General, but it will take %d Army morale points to do "
    "it.\nDo you wish to try?";
inline constexpr const char* kRallyConfirmFailureFormat =
    "%s still doesn't want to fight.\nYour glib tongue may impress them, however.\nSpend %d Army "
    "Morale Points to gain 5 morale points?";
inline constexpr const char* kRallySuccessFormat =
    "To the flag, boys!\nShow them what you are made of !\n\n%s has rallied and will reform.";

// combat_DrlCalcRallyCost (00463aa0): the cost-ESTIMATE ladder, run
// independently of the real attempt below (orders.md's own "a separate
// simulated ladder, not a readback of the real attempt" finding) --
// `roll=1..5`, first roll whose `attemptRally(..., roll)` (combat.h, reused
// rather than re-deriving `FUN_00463a00`'s own class threshold table a
// second time) clears the threshold wins; exhausting all 5 clamps to
// `roll=5`. Cost = `unit.men[+0xbc] * roll / 10`, a signed TRUNCATING
// integer division (raw disasm `imul;cdq;idiv` at `0x463b0d-0x463b18` --
// C++'s own `/` on two `int`s already truncates toward zero, matching the
// original bit-for-bit, no extra rounding call needed).
//
// PORTED (Stage 10 T11 fix round -- was a DISCLOSED GAP, closed by
// objdump-verified raw bytes, combat.h's own `attemptRally`/
// `calcAttackNumber` citations have the full push-sequence recovery): the
// loop's own `roll` counter now feeds `calcAttackNumber`'s `rallyRollBonus`
// (`param_5`), and every call here forces `indirectFire=true` (`param_4==
// 7`) -- both exactly matching this ladder's own raw bytes
// (`0x463aca-0x463adc`). `attackNumber` now climbs by `0.016` per rung
// (`combat.h`'s own citation has the derivation), so a genuine roll of 2, 3,
// or 4 is reachable here, matching the original.
int rallyCost(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons,
             const TerrFxTable& terrFx, const TransFxTable& transFx, const TileInfoTable& tileInfo,
             const ScenarioMap& map);

// Why a routed unit's manual Rally click was refused, or `kNone` if it
// wasn't. Ordered to match `input_HandleUnitActionClick`'s own gate
// sequence: the outcomeCode==2 entry test, then precondition A (MP), then
// precondition B (pool).
enum class ManualRallyRefusal {
    kNone,
    kNotRouted,            // outcomeCode != 2 -- this action isn't even offered
    kNotEnoughMp,          // precondition A: movePoints < UNITTYPE.MP -- string 199
    kInsufficientMorale,   // precondition B: pool[side] < rallyCost(unit) -- string 201, needs cost/pool
};

// Pure plan for a manual Rally click -- every precondition AND (when both
// clear) the real 5-try attempt ladder, with NO state mutation (orders.md's
// own citation: `combat_DrlAttemptRally(unit, 0)` only ever gets called
// after BOTH gates pass, so a refused plan never even reaches the real
// ladder). `cost`/`pool` are populated on `kInsufficientMorale` (string
// 201's own two `%d`s) and on a resolved (non-refused) plan; left at 0 for
// `kNotRouted`/`kNotEnoughMp` (their own strings carry no numbers).
//
// The real attempt (`combat_DrlAttemptRally`, `param_2==0`) re-runs the
// SAME `roll=1..5`/`attemptRally(..., roll)` ladder shape `rallyCost`'s own
// estimate above does. `attemptRally` is a pure function of `(state, roll)`
// -- it draws no RNG and nothing about `state` changes between the two
// back-to-back calls a real click makes -- so in THIS port (matching the
// ORIGINAL, per `combat_DrlCalcRallyCost`'s own bytes using the identical
// push shape as the manual loop) the real ladder's own `rollsUsed` is
// always identical to `rallyCost`'s own estimate roll. The two loops are
// still modeled as two separate calls here (not a single shared roll
// count), matching the original's own two independent loops, rather than
// as an optimization that would obscure this identity as an artifact of
// the port's own code structure instead of a property of the formula.
struct ManualRallyPlan {
    ManualRallyRefusal refusal = ManualRallyRefusal::kNone;
    bool succeeded = false;
    int rollsUsed = 0;
    int cost = 0;
    int pool = 0;
    // On a resolved plan, the cost the 0x70 question names and stores at [0x4fd4cc]:
    // roundHalfAway(double(men * k) * 0.1), k = rollsUsed on success (463d25..463d48) and 5 on failure
    // (463c4d..463c6b, men * 5.0 * 0.1). Not `cost`, the truncated 00463aa0 estimate the pool gate reads:
    // 15 men at roll 1 ask 2 against an estimate of 1. 0 on a refused plan.
    int askedCost = 0;
};
ManualRallyPlan planManualRally(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                                const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                                const TileInfoTable& tileInfo, const ScenarioMap& map);

// The computer's answer to the 0x70 morale question, the one answer the Rally and the paid Charge share
// (00477660 case 0x70, 477799..4777cd): Yes when the pool >> 2 (sar, signed) exceeds `cost`.
// DEVIATION (#302): the original reads the Confederate pool [0x4ec19c] for either side (the side test at
// 4777ab is dead); this reads `side`'s own pool. Callers: computerAcceptsRally and the computer's paid-Charge
// confirm (BattleScreenInput::issueAttackOrderWithChoice).
bool computerAcceptsMoraleSpend(const BattleState& state, int side, int cost);

// A resolved Rally plan's 0x70 answer: computerAcceptsMoraleSpend against `plan.askedCost`. A No (463d19 /
// 463de2) builds no command: the unit stays routed and keeps its MP.
bool computerAcceptsRally(const BattleState& state, int unitIdx, const ManualRallyPlan& plan);

// Applies an UNREFUSED plan's 'Y' (succeeded) or 'B' (failed) apply-handler
// effects (`input_ApplyRallyCommand`/`0044c850` resp.
// `input_ApplyRallyFailCommand`/`0044ca90`, orders.md's own effects table --
// `plan.rollsUsed` is both handlers' shared `payload[1]`): the side's
// `moralePool` debited by `unit.men * rollsUsed / -10` (the SAME signed
// truncating division as the cost estimate, opposite sign), `historyStat +=
// rollsUsed * 4`, `mp` zeroed UNCONDITIONALLY either way. 'Y' additionally
// clears `outcomeCode` to 0 (`battle_state.h`'s outcomeCode writers; the
// automatic sweep above is the other) -- 'B' leaves it routed. The roster `+0xe4`
// retreat-scratch flag 'Y' also zeroes is NOT modeled (orders.md's own "not
// a state the port needs to model" verdict -- pure scratch space for an
// in-flight retreat resolution this port has no equivalent concept of).
// Clears the undo stack unconditionally on either outcome (Rally is grouped
// with Attack/Dig-in/Rest as an undo-barrier order, `param_4`'s own
// always-`1`/never-cleared undoable-bit finding, orders.md §4's extended
// directive) -- never pushes an entry (Rally, like dig-in/rest, is not
// itself undoable). Returns `OrderResult` like every sibling apply-function
// in this file (`applyDigIn`/`applyRest`/`applyFormationToggle`) rather than
// `void` (Stage 10 T11 quality fix round): a no-op (no state change, `undo`
// untouched, `{false, <reason>}`) when `plan.refusal != kNone` -- defensive:
// a refused plan should never reach here (the shell only commits after a
// clean `planManualRally` AND a Yes on the confirm modal), but this never
// lets a caller bug silently apply a bogus 'Y'/'B'. `{true, ""}` on a real
// apply.
OrderResult commitManualRally(BattleState& state, int unitIdx, const ManualRallyPlan& plan, UndoStack* undo);

// ---- Charge (Stage 11 Task 3, orders.md "1b. Charge") ----
//
// `input_HandleAttackClick`'s (`00416c10`) HTHCF/Charge toggle, gated by
// `combat_DrlCanWeAttack`'s (`00491260:66-84`) call into
// `combat_DrlCheckAttackMoraleAffordable` (`00464a70`) -- Approach A (spec's
// own Decision 2): Charge is an ATTACK OPTION, not a separate committed
// order, so this file offers the SAME split shape `planManualRally`/
// `commitManualRally` above do: a pure plan here, with the actual attack
// (and its pool debit / historyStat credit) left for `resolveAttack`'s own
// accepted-Charge path (`AttackOptions::eligibility.charge` = kAccepted) to apply --
// `planCharge` itself never mutates `state`.
//
// Four binding UI strings (string_3.txt ids 36/37/39/44, re/export-
// resources/string_3.txt -- Task 2's own pin has the slot-id table), same
// newline-collapse convention as the kRally* strings above: a continuation
// line with NO leading space in the raw resource is a deliberate paragraph
// break (kept as a literal "\n"); none of these four entries' own
// continuation lines carry a leading space, so each is joined verbatim,
// line-for-line, with "\n" (id 39's own line 1 keeps its raw trailing
// space before that "\n" -- verbatim means verbatim, not cleaned up).
inline constexpr const char* kChargeInsufficientMoraleText =
    "You can not talk those boys into chargin' now.\nGive 'em some time to recover,\nor win some "
    "real victories and raise the Army's morale.";
inline constexpr const char* kChargeConfirmFormat =
    "They will do it for you, Sir,\nbut you need to put your silver tongue to work.\n(%d Army "
    "morale points needed to charge).";
inline constexpr const char* kChargeLosingHeartText =
    "Sir, these lads might have \ncharged for you earlier today,\nbut they are losing heart.\nTry "
    "again when the Army's morale is higher.";
inline constexpr const char* kChargeNotEnoughSupplyText =
    "Sir, cartridges are too low to last through a charge.\nIf we go in in line,\nwe can get off "
    "one more good volley.";

// Why a Charge was refused, or `kNone` if it wasn't (including the FREE
// charge -- see `ChargePlan` below). Not the same ordering-by-gate-sequence
// convention `ManualRallyRefusal` uses above: `00464a70`'s own ladder isn't
// a flat precondition list, it has branches that fall all the way through
// to `kNone` (the free-charge returns) -- see `planCharge`'s own citation
// for the exact order.
enum class ChargeRefusal {
    kNone,
    kLosingHeart,          // string 39 -- readiness short of threshold-0.3, OR the roll ladder never
                            // clears, OR cost rounds to 0 (00464a70's own fall-through `return 7`)
    kInsufficientMorale,   // string 36 -- pool[side] < cost; cost/pool populated
};

// Pure plan for a melee attack's Charge option -- `00464a70`'s own gate,
// ported EXACTLY in order (this function's own `.cpp` citation has the raw
// disasm walk). `rollsUsed`/`cost`/`pool` are 0 on the FREE-charge path
// (`needsConfirm=false` -- the attack still proceeds AS a charge, HTHCF on,
// no pool debit: `00464a70`'s own "an > threshold", "troopsInHex == 0", and
// "effectiveStrength/troopsInHex > 6.0" returns all report success (0) with
// the affordability flag left SET, not cleared -- Task 4's own
// `resolveAttack` is what actually reads `needsConfirm==false` as "issue at
// once, no modal"). A `kNone` result with `needsConfirm=true` is the normal
// paid-confirm path (`rollsUsed`/`cost`/`pool` all populated).
struct ChargePlan {
    ChargeRefusal refusal = ChargeRefusal::kNone;
    bool needsConfirm = false;
    int rollsUsed = 0;
    int cost = 0;
    int pool = 0;
};

// `combat_DrlCheckAttackMoraleAffordable` (`00464a70`), `param_4=1` (the
// human-click shape -- `param_4=0`, the AI's own early-checks-only shape
// Task 6 needs, is a DIFFERENT caller Task 6 adds, not modeled here). In
// order:
//   1. `threshold = (unitClassOf(unit)==5 && unit.formation==0) ? 1.2 :
//      1.4` (`00464a70`'s own `0x3ff33333`/`0x3ff66666` raw doubles --
//      class-5-mounted-cavalry gets the LOWER bar).
//   2. `an = calcAttackNumberAtHex(unit, targetHexId, fromHexId)` -- direct
//      (`param_4==4` in the original, NOT the Rally ladder's indirect `==7`),
//      keyed by the target hex with the attack-from hex as the elevation's own hex.
//   3. `ready = chargeReadiness(unit, targetHexId, fromHexId)`; `ready <
//      threshold - 0.3` (raw `.rdata` `_DAT_004ea1e0` = 0.3) -> `kLosingHeart`
//      -- BEFORE any pool check, unconditionally (a pool of 0 does not
//      change this answer).
//   4. `an > threshold` -> free charge: `kNone`, `needsConfirm=false`,
//      `rollsUsed=cost=0`.
//   5. `targetHexId` empty (`state.unitsAt(targetHexId).empty()`) -> the
//      SAME free-charge return as step 4 (no opponent to fight -- a
//      pathological input this port never actually reaches from a real
//      melee click, since the target hex is the click's own target, but
//      ported for fidelity).
//   6. `effectiveStrength(unit) / sumTroopsInHex(targetHexId) > 6.0`
//      (`_DAT_004ea2b8`, raw) -> the SAME free-charge return -- float
//      division in the original, compared here as `double`.
//   7. Ladder: `for roll=1..5: if calcAttackNumber(..., rallyRollBonus=roll,
//      ownHexOverride=fromHexId) > threshold: break` (the SAME 0.016/roll
//      climb `orders::rallyCost`'s own ladder uses, combat.h's own
//      citation) -- none clears -> `kLosingHeart`.
//   8. `cost = state.units[0].men * roll / 5` (integer, truncating --
//      **the unit-zero pricing quirk**, `00464a70:54`/`0044d2b0:26`: the
//      original prices the charge off `g_UnitDataTable[DAT_005f3168]`, a
//      campaign-session BSS global (VA `0x5f3168`) that NO instruction in
//      the binary ever WRITES -- objdump shows only reads (`44d347`,
//      `44d371`, `464be1`, `4759fa`) and the save-session block's own
//      matching read/write of that same zero (`49e5a6`/`49ed1f`). In every
//      real session this resolves to roster unit 0's CURRENT strength, not
//      the CHARGING unit's -- owner-approved (spec Decision 4: "Looks
//      right, continue"), ported faithfully rather than "fixed" to
//      `unit.men`. `cost == 0` -> `kLosingHeart` (`00464a70`'s own
//      fall-through `return 7` when `0 < iVar2` is false).
//   9. `pool[unit.side] < cost` -> `kInsufficientMorale` (`cost`/`pool`
//      populated); else `kNone`, `needsConfirm=true`,
//      `rollsUsed=roll`, `cost`, `pool`.
// The supply-minus-Charge rule (00491260 rung 8, code 6) is the melee ladder's
// (combat_eligibility.cpp), not this gate's.
//
// Pure (no state mutation) and draws no RNG (`calcAttackNumber` is
// deterministic, same as `planManualRally`'s own citation).
ChargePlan planCharge(const BattleState& state, int unitIdx, int targetHexId, int fromHexId,
                      const SpreadTable& unitTypes, const SpreadTable& weapons, const TerrFxTable& terrFx,
                      const TransFxTable& transFx, const TileInfoTable& tileInfo, const ScenarioMap& map);

// The two steps 00464a70 and 00464ca0 share. Step 1's threshold: 1.2 for class 5 in formation 0, else 1.4.
double chargeThreshold(int unitClass, int formation);
// Step 3's gate: readiness below threshold - 0.3 (4ea1e0) loses heart; equality passes.
bool chargeReadinessShort(double readiness, double threshold);
// 00464ca0: the hex-free head of 00464a70 for the morale meter colour (0047a030). The threshold, then
// chargeReadinessShort on chargeReadinessInPlace (004650b0) -> false (464d0d..464d23), then
// threshold < attackNumberInPlace (00464e00; strict, 464d2c..464d39). No free-charge shortcuts, no roll
// ladder and no pool.
bool chargeReadyInPlace(const BattleState& state, int unitIdx, const SpreadTable& unitTypes);

}  // namespace cwg2
