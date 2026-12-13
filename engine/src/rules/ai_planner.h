#pragma once

#include <optional>
#include <unordered_map>
#include <vector>

#include "gamedata/aiprefs.h"
#include "gamedata/game_set.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/rng.h"
#include "rules/rule_tables.h"

namespace cwg2 {

// The DRL AI planner port (re/notes/ai.md "Planner decisions", Stage 7 Task
// 12/12b's RE-prep + Task 13's port). Ports `ai_DrlSetupTurnOrders`
// (004a6e70) end to end: group formation, strategy pick + propagation, and
// the 13-arm per-unit order-emission table -- everything ai.md pins as
// PLANNER-TIME logic (runs once, at the start of the AI side's half, before
// any order executes). What stays OUT of this file, per ai.md's own
// structural split and Task 13's brief:
//   - The EXECUTOR-side redirect tree (`ai_DrlRedirectOrder`'s 14 unit-type
//     sub-handlers for actions 6/7/9/10) -- that dispatches PER ORDER, AT
//     EXECUTION TIME, reading live board state as each order comes up in the
//     queue. Task 14 owns it.
//   - The funnel (`ai_DrlProcessOrderMessage`) that turns a resolved order
//     into an actual move/attack game command. Also Task 14.
//
// ================================ SCOPE NOTE ================================
// ai.md itself flags roughly a dozen of this pipeline's own sub-helpers as
// UNOPENED interiors (scalars/thresholds this RE pass's owner explicitly
// ruled "approximate, no dig" -- ai.md's "the ~12 ai_Assign*GroupOrders
// scoring sub-helpers were EXCLUDED from this grind per the owner's ruling").
// Every approximation below is a deliberate, cited port decision, not a
// missed spec: each is marked `// APPROXIMATION (owner-ruled, ai.md §...)`
// at its call site. The PORTED STRUCTURE (group table shape, the posture
// enum, the order-code enum, the strategy 0=Attack/1=Defend polarity, the
// aiprefs chance gates, the corrected Rest-gate polarity, the 13-arm
// emission table's action/target mapping) is faithful; the UNOPENED SCALAR
// INPUTS to a handful of gates (viability, HQ lookup, defensive-score
// escalation) are replaced with the smallest defensible substitute ai.md's
// own text suggests, each cited individually. UPDATED (Wave 8 Task H): the
// four hex/target SCORER functions (FUN_004369e0/FUN_00436e90/FUN_00436c90/
// FUN_00436910) that were unopened when this note was first written are now
// PORTED, faithfully, for decision-values 6/8/10/0xb-else/0xc -- see
// `scoreFriendlyHex`/`scoreEngineerHex`/`scoreAttackTargetHex` below. What
// stays approximated in that specific slice is narrower now: not the
// scorers' own arithmetic (real), but the three Assign*/combine-and-pick
// WRAPPER functions around them, which ai.md's own "REFUTED" section
// confirms were never traced at all (a DIFFERENT, still-genuinely-unopened
// wall) -- each combinator below cites that distinction individually.
// `bestAdjacentAttackHex` (decision-value 9, outside this task's scope)
// still uses its own older nearest-enemy-distance placeholder; its own
// citation flags this as a residual fidelity gap, not a fresh guess.
// ==============================================================================

// g_AiGroupTable posture codes (+0x20, ai.md's fully-enumerated predicate
// table). kDefault (0x7d2) is the pre-predicate seed value AND the value a
// group keeps if none of the five predicates match. NOTE: 0x7d3 ("prioritize
// me") is a real posture VALUE ai_DrlEmitGroupOrders' own worklist-ordering
// and posture-switch both branch on, but ai.md found NO writer for it
// anywhere in this pass's callgraph ("a residual gap") -- this port's own
// formGroups (below) never produces it either, so the corresponding
// worklist-priority bucket and posture-switch arm are both permanently empty
// here, matching the original's own observed (if unexplained) behavior.
enum class AiPosture {
    kDefault = 0x7d2,
    kOrgEchelon = 0x7d5,        // ai_DrlGroupOrgEchelonFlagCheck
    kRanged = 0x7d6,            // ai_DrlGroupHasRangedUnit
    kMajorityLight = 0x7d4,     // ai_DrlGroupMajorityLightUnits
    kNaval = 0x7d7,             // ai_DrlGroupHasNavalUnit
    kMajorityEngineer = 0x7d8,  // ai_DrlGroupMajorityEngineer
};

// g_AiGroupTable's +0x28 "current order" enum (ai.md's own assembled list).
// This port's assignGroupOrders/assignDefensiveGroupOrder never produce 9,
// 10, or 0xe (see their own citations below -- the escalations that would
// produce them read unopened interiors, approximated OUT rather than
// guessed) -- kept in the enum anyway since emitGroupOrders' own 13-arm
// switch still handles them correctly (dead code today, live the moment a
// future pass opens those escalations and starts producing them).
namespace AiGroupOrder {
inline constexpr int kIdle = 5;
inline constexpr int kAttack = 6;
inline constexpr int kDefend = 8;
inline constexpr int kDefendFallback = 9;
inline constexpr int kDefendRelocate = 10;
inline constexpr int kRetreat = 0xd;
inline constexpr int kAggressiveAttack = 0xe;
inline constexpr int kNone = 99999;  // NAI_GLOBAL_NONE
}  // namespace AiGroupOrder

// One g_AiGroupTable record, trimmed to the fields this port's own pipeline
// reads/writes (ai.md's "Group table" section). +0xc/+0x14 are folded into
// ONE `objectiveHex` (ai.md: "the two track together, not independently
// observed to diverge"). +0x24 (per-turn accumulator, "not otherwise traced
// this pass") and +0x2c (phase-1 default selector, "not independently
// observed written outside ai_DrlFormGroups's 99999 init" -- i.e. always
// NAI_GLOBAL_NONE in practice) are OMITTED: the first is write-only/unread
// anywhere this pass traced, the second is a compile-time constant given
// that finding (emitGroupOrders hardcodes phase 1's starting value to
// AiGroupOrder::kNone directly rather than storing a field that never
// varies). Phase-1/phase-2 unit lists (+0x38/+0x3c, +0x40/+0x44) are also
// OMITTED: ai.md pins ai_DrlFormGroups populating ONLY the phase-0 list
// (+0x30/+0x34) via its clustering loop -- how phase-1/phase-2 ever get
// populated in the original was never traced this pass (a genuine ai.md
// gap, not chased here per the owner's "approximate, no dig" ruling on the
// Assign* family) -- so this port's own group table only ever has phase-0
// members, and emitGroupOrders' 3-phase loop (below) naturally emits zero
// orders for phases 1/2 as a direct consequence, not a separate omission.
struct AiGroup {
    bool active = false;
    int objectiveHex = -1;         // +0xc/+0x14 combined, -1 = unset
    AiPosture posture = AiPosture::kDefault;  // +0x20
    int order = AiGroupOrder::kNone;          // +0x28
    std::vector<int> phase0;       // +0x30/+0x34: BattleState::units indices
    bool operator==(const AiGroup&) const = default;
};

// Cwg2AiOrderRec (ai.md's order-record table, Stage 7 Task 11's pinned
// layout), trimmed to the 6 fields this pass identified a role for. +0x08/
// +0x0c/+0x1c stay genuinely opaque (ai.md: "no read site traced this
// pass") -- omitted, since nothing this port builds or Task 14 will need to
// read them (every consumer ai.md traces reads unitNum/action/auxTarget/
// targetHex/skipFlag/groupIndex only).
struct AiOrder {
    int unitNum = -1;      // +0x00 [RE ai.md: unitNum, CORRECTED pin]
    int action = 0;        // +0x04 [RE ai.md: action code]
    int auxTarget = -1;    // +0x10 [RE ai.md: multi-purpose -- Dig-In move-to hex / cached unit hex id]
    int targetHex = -1;    // +0x14 [RE ai.md: targetHex, CORRECTED pin]
    bool skipFlag = false; // +0x18 [RE ai.md: skipFlag -- always false out of the planner, "zeroed by ai_DrlAppendOrder at insertion"]
    int groupIndex = -1;   // +0x20 [RE ai.md: groupIndex -- index into AiPlan::groups]
    bool operator==(const AiOrder&) const = default;
};

// Action codes this planner actually queues into AiOrder::action (ai.md's
// executor-arms table + ai_DrlEmitGroupOrders' 13-arm table). 6/7/9/10 are
// PLANNER-INTENT-but-executor-dead codes (ai.md: "never directly executed --
// always resolved through [ai_DrlRedirectOrder] before submission") -- this
// planner never queues bare 6/7/9/10 itself; where the ORIGINAL's emission
// table would (decision-values 6/8/9/10/0xb-else/0xc), see this header's own
// "smallest approximation" note on planAiTurn.
namespace AiAction {
inline constexpr int kNoop = 1;
inline constexpr int kMoveToCombatLine = 2;
inline constexpr int kAttack = 3;
inline constexpr int kDigIn = 4;
inline constexpr int kRest = 5;
inline constexpr int kAttackVariant = 0x4b;
inline constexpr int kMoveAdjacent = 0x4c;
inline constexpr int kAttackAtScoredHex = 0xa;  // decision-value 9's own queued action (ai.md: "unconditional 0xa (10)")
inline constexpr int kTerminator = 0x49;
// Wave 8 Task H: decision-values 8/10/0xb-else's real redirect landing
// (ai.md: "ai_DrlAssignBestScoredHex ... re-queues action 9") -- now that
// this planner computes a REAL per-unit scored target for these arms
// (bestScoredFriendlyHex, below) instead of the "smallest approximation"
// combat-line alias, it queues the SAME numeric action the original does.
// Driver-dispatched identically to kAttack/kAttackVariant/
// kAttackAtScoredHex (plain move-toward-or-attack `targetHex`, no
// groupIndex override -- unlike kMoveToCombatLine, which the driver
// deliberately overrides from `groupIndex` instead of trusting `targetHex`,
// this action's targetHex IS the real, per-unit answer and must survive).
inline constexpr int kMoveToScoredHex = 9;
// Decision-value 6's real redirect landing (ai.md: "ai_DrlAssignNearestUnusedTarget
// re-queues action 6") -- also case 0xc's own `<1` sub-branch pairing,
// per ai.md's own citation ("the SAME pairing decision-value 6 uses").
// Same driver dispatch shape as kMoveToScoredHex above.
inline constexpr int kAttackNearbyTarget = 6;
}  // namespace AiAction

// True when ai_DrlExecuteOrder 00475b00 sends `action` (for a unit of type class `unitClass`) to
// ai_DrlRedirectOrder 00436230: actions 6/7/9/0xa (475b6f..475ba0), and action 3 for classes
// 2/3/4/5/6/0xb/0xc (475ba6..475bce). Its routed rewrite (436274) comes before any selectable test. The
// port's kAttackNearbyTarget (6) and kMoveToScoredHex (9) carry the original's own action numbers.
bool redirectsBeforeSelectable(int action, int unitClass);

// ai_DrlIsUnitSelectable 00475930. All state.units records are on the board (placementGate == 0).
bool aiUnitSelectable(const BattleState& state, int unitIdx, const RuleTables& tables);

// Wave 8 Task H: the map-derived inputs the real per-arm scorers need (a
// per-hex, per-side VP value -- the live list8[side], BattleState::vpValueAt -- and terrain effects
// via the SAME state_BuildTerrainEffects-family machinery movement.h/
// combat.h already use) that this file is otherwise deliberately
// ScenarioMap-free about (see planAiTurn's own citation below). Bundled
// into one optional struct, all-null by default, rather than 4 separate
// mandatory parameters: a caller that doesn't have a ScenarioMap yet (every
// existing test call site) keeps compiling unchanged and gets the SAME
// graceful-unresolved-terrain tolerance `rules::terrainEffectSum` already
// has (a null member degrades a scorer term to its "no data" value, never a
// crash) -- mirrors this header's own established `previous=nullptr`
// convention for "the caller doesn't have this input yet."
struct AiMapContext {
    const ScenarioMap* map = nullptr;
    const TileInfoTable* tileInfo = nullptr;
    const TerrFxTable* terrFx = nullptr;
    const TransFxTable* transFx = nullptr;
};

// Per-PLAN "already used" tracking the real ai_DrlAssignBestScoredHex/
// ai_DrlAssignBestScoredAttackHex/ai_DrlAssignNearestUnusedTarget interiors
// imply (ai.md's own table: all three redirects pick an "unused candidate")
// but whose own bodies are UNOPENED (ai.md's "REFUTED" section -- these 3
// wrapper functions were never traced this pass, unlike the gatherers/
// scorers they compose). APPROXIMATION: a usage CAP of 2 per candidate
// (hex or enemy-unit index), applied uniformly across all three combinators
// below -- ai.md's own text only names the cap explicitly for the
// enemy-unit case ("usage-cap 2"), so extending the SAME cap to the two
// hex-target combinators is this port's own choice, not independently
// pinned for those two. Lives for exactly one planAiTurn call (constructed
// fresh each call, never persisted across halves -- ai.md gives no
// evidence the original's own usage tracking survives past one emission
// pass either).
struct AiTargetUsage {
    std::unordered_map<int, int> hexCount;         // candidate hexId -> times chosen
    std::unordered_map<int, int> enemyUnitIndexCount;  // candidate unit index -> times chosen
};

// ai_DrlBuildCombatLine's own irrelevant-placeholder targetHex (ai.md: "0x1f9
// (505, unused sentinel)... irrelevant -- ai_DrlBuildCombatLine recomputes
// the real staging hex from groupIndex" -- Task 14's own territory).
inline constexpr int kAiCombatLineSentinelHex = 0x1f9;

// The planner's own output: the order queue plus the group table the
// redirect-tree execution (Task 14) needs group objective hexes from
// (ai.md's own note that 6/7/9/10 resolution reads group-cached target
// hexes via `groupIndex`). Exposed as one pair rather than two separate
// return values so a driver can't accidentally consume one without the
// other -- every order's own `groupIndex` is meaningless without `groups`.
struct AiPlan {
    std::vector<AiOrder> orders;
    std::vector<AiGroup> groups;
    // g_AiGlobalStrategy[state.currentSide] this call computed (ai.md's
    // CORRECTED 0=Attack/1=Defend polarity) -- exposed so Task 14's
    // redirect-tree execution can read it without recomputing (recomputing
    // would re-draw the SAME `chanceRng` gate a second time and diverge from
    // what this plan's own orders were actually built against). Several
    // redirect handlers read `g_AiGlobalStrategy[side]` directly at
    // execution time (ai.md: ai_DrlRedirectEngineer's own strategy-keyed
    // mask checks) -- this is that value, frozen at plan time.
    int globalStrategy = 0;
    bool operator==(const AiPlan&) const = default;
};

// ---- Pure per-unit tactics helpers -----------------------------------
// Needed by BOTH this file's own emission table (decision-values 2/3/5/7/9)
// AND Task 14's redirect-tree execution (ai.md: the redirect tree's common
// per-handler shape calls the SAME "enemies within range" primitive this
// planner already needs) -- kept here as pure, independently-tested
// functions per Task 13's brief, so Task 14 only wires rather than re-derives.

// ai_DrlCountEnemiesWithinRange (0043????, ai.md "fully pinned"): counts
// OPPOSING-side units occupying a hex within `hexDistance <= radius` of
// `hexId` -- "how many enemies are within N hexes." `unitIdx` supplies the
// SIDE (its own side's opponent is who gets counted), matching the
// original's own `(unit, hex, radius)` signature.
int countEnemiesWithinRange(const BattleState& state, int unitIdx, int hexId, int radius);

// ai_DrlShouldCharge (`FUN_004373d0`, Stage 11 Task 6, orders.md "AI
// verdict"): the AI seat's OWN charge decision, the executor-side analog of
// the human's `toggleCharge()` panel gesture -- `ai_DrlProcessOrderMessage`
// (`00476e60:266-277`) calls this (as `unit`/`targetHexId`) right before an
// AI melee attack, and sets the charge flag when it returns true. Ported
// off `re/export/decomp/004373d0_FUN_004373d0.c`, verbatim order:
//   supply < 4 -> false
//   own = unitFireEstimate(unit)                          // combat_DrlUnitFireEstimate, 00465a20
//   def = hexFireEstimate(firstOccupantOfTargetHex)        // combat_DrlHexFireEstimateSum, 00465370
//   def < 1 -> true
//   class == 5 && formation == 0 -> true   // "mounted cavalry" per the raw
//     bytes' own condition -- NOTE this is `formation==0`, the OPPOSITE
//     value `applyMountedLongRangeScale`'s own class==5 mounted-scale check
//     uses (`formation==1`, combat.h's own citation). Two independently
//     byte-verified functions, two different formation values -- not a
//     port inconsistency to "fix into agreement."
//   own / def > 4.0 (`_DAT_004ea118`, raw-PE-verified) -> true
//   else false
// `targetHexId`'s occupant list is assumed non-empty by construction (the
// original asserts `unitOccupancy > 0` here -- this function is only ever
// called once `state_ClassifyHexOccupant` has already confirmed the target
// hex holds a live enemy, orders.md's own "AI verdict" citation); an empty
// hex degrades to `false` here defensively rather than asserting, matching
// this codebase's usual bounds-tolerant convention.
// `difficulty`: DAT_005f3df8 for both estimates' 00466190 term (Prefs::difficulty).
bool aiShouldCharge(const BattleState& state, int unitIdx, int targetHexId, const SpreadTable& unitTypes,
                    const SpreadTable& weapons, int difficulty);

// ai_DrlShouldDigInInstead (ai.md "the recurring dig-in-instead gate, cases
// 2/3/5/7"): `countEnemiesWithinRange(unit, unit.currentHex, 2) != 0` --
// "an enemy is within 2 hexes." Every "true" branch degrades a unit's order
// to Dig-In regardless of the group's assigned posture.
bool shouldDigInInstead(const BattleState& state, int unitIdx);

// ai_DrlBestAdjacentAttackHex (decision-value 9's own target computer,
// ai.md "opened"): tries each of the 6 neighbor hexes, keeps the
// best-scoring PASSABLE one not already in direct-attack range, starting
// from the unit's own current-hex score as baseline; the unit's own hex if
// no neighbor beats that baseline (never returns an unreachable/blocked
// hex). // APPROXIMATION (owner-ruled, decision-value 9 -- OUT of Wave 8
// Task H's own scope, unlike 6/8/10/0xb-else/0xc): this port's own scorer
// is "distance to the nearest enemy unit, lower is better" (closing the gap
// toward a fight) -- a defensible stand-in matching the function's own
// documented ROLE ("picks a target hex" for an attack-postured unit that
// isn't yet in range), not a guess at FUN_004369e0's actual arithmetic.
// SUPERSEDED CLAIM, corrected: an earlier pass of this citation called
// FUN_004369e0 itself "UNOPENED" -- it no longer is (Wave 8 Task H opened
// it as `scoreFriendlyHex`, below) -- but THIS helper was deliberately left
// on its own older placeholder rather than switched to the real scorer,
// since decision-value 9 wasn't in that task's own named scope; a future
// pass reusing `scoreFriendlyHex` here instead would be a legitimate
// fidelity upgrade, not a correction of a wrong claim. "Passable"/"not
// already in range" are approximated as "on-board and not currently
// occupied by a friendly unit at the 2-stacking cap" -- movement legality/
// terrain cost isn't threaded through THIS pure helper specifically (no
// SpreadTable/ScenarioMap dependency here) -- NOT a claim about the file as
// a whole any more: `scoreFriendlyHex`/`scoreEngineerHex`/
// `scoreAttackTargetHex` below (Wave 8 Task H) DO take `AiMapContext`, so
// "this file is gamedata-only, no ScenarioMap" is no longer true file-wide,
// only of the three PRE-EXISTING approximations that predate that task
// (this one, `computeObjectiveHex`, `repositionTargetForClass` -- each
// still cited individually where it applies).
int bestAdjacentAttackHex(const BattleState& state, int unitIdx, const SpreadTable& weapons);

// ai_DrlRepositionTargetForClass (decision-value 0xb's own direct-branch
// target computer, ai.md "opened"): the PINNED default -- any class other
// than HQ(4)/Engineer(2) returns the unit's own current hex (a no-op
// target). // APPROXIMATION (owner-ruled, ai.md's own HQ/Engineer helpers
// FUN_00435aa0/00436070/00435e60/00435c80/00435d70 are UNOPENED): this port
// applies the SAME pinned default to every class, including HQ/Engineer --
// ai.md's own note flags the HQ branch's tail as "possibly vestigial" even
// in the original (its N-step walk call uses a literal N=0, a functional
// no-op on current evidence), so collapsing HQ/Engineer onto the same
// current-hex default is a bounded, low-risk simplification, not an
// arbitrary guess.
int repositionTargetForClass(const BattleState& state, int unitIdx, const SpreadTable& unitTypes);

// ---- Wave 8 Task H: the real per-arm hex/target scorers -----------------
// re/export/decomp bodies: FUN_004369e0 (melee/short-range), FUN_00436e90
// (ranged sibling FUN_004369e0 itself delegates to when the scoring UNIT's
// own weapon Range>1 -- NOT a caller-side class switch: opening
// FUN_004369e0's body shows it dispatches internally), FUN_00436c90
// (Engineer sibling), FUN_00436910 (attack-target score). All four
// terrain-dependent terms (Move/Prepared/Natural/Morale) resolve through
// `mapCtx`; a null member degrades that term to its documented "unresolved"
// value (see each function's own .cpp citation) rather than inventing one.

// FUN_004369e0/FUN_00436e90 combined: scores a FRIENDLY-or-empty hex for a
// melee/short-range unit (delegates to the ranged formula internally when
// the unit's own weapon Range>1, matching the decompiled body's own
// dispatch -- this is NOT a caller-side "pick scorer by class" switch).
int scoreFriendlyHex(const BattleState& state, int unitIdx, int hexId, const SpreadTable& unitTypes,
                     const SpreadTable& weapons, const AiPrefs& prefs, const AiMapContext& mapCtx);

// FUN_00436c90: the Engineer-class sibling of scoreFriendlyHex, strategy-
// keyed (ai_DrlEmitGroupOrders' own `plan.globalStrategy`, 0=Attack/
// 1=Defend). APPROXIMATION (owner-ruled, ai.md): FUN_00437750, the
// structure-target probe both call sites test only zero/nonzero, is itself
// UNOPENED past its own boolean role -- its five class-keyed value
// delegates are NOT ported (task's own explicit instruction). Substituted
// with the SAME "hex carries one of {0x100,0x4000,0x200} directly" test the
// formula's own `local_8` computes independently, since no better proxy is
// available without those delegates.
int scoreEngineerHex(const BattleState& state, int unitIdx, int hexId, int globalStrategy,
                     const AiMapContext& mapCtx);

// FUN_00436910: scores a candidate ENEMY-owned objective hex for an
// attack-postured unit -- VP terms (x3 opposing-side, x5 own-side) plus a
// distance term, divided by the count of enemy units within 3 hexes of the
// candidate (risk discount) when that count is positive. No AiPrefs weight
// anywhere in this formula (unlike scoreFriendlyHex/scoreEngineerHex) --
// re-derived and confirmed directly against the decompiled body, not an
// oversight.
int scoreAttackTargetHex(const BattleState& state, int unitIdx, int hexId, const AiMapContext& mapCtx);

// ---- Wave 8 Task H: the three candidate gatherers ------------------------
// re/export/decomp bodies, pinned (radii/filters/caps read directly off
// each function): FUN_00437bb0, FUN_00437520, FUN_00437e60.

// ai_DrlFindNearbyFriendlyHexes: every on-board hex within `radius` of
// `centerHex` that is either empty or occupied by a `unitIdx`-side unit
// (first occupant only, matching the decompiled body's own single-occupant
// read). "On-board" APPROXIMATED as non-negative col/row -- the SAME
// convention bestAdjacentAttackHex's own citation already uses (no
// ScenarioMap threaded into this specific check; unlike the scorers above,
// the gatherers' own board-bound test doesn't need per-hex DATA, just an
// upper/lower bound this port doesn't have without a map). Capped at 2000
// (the decompiled body's own cap, unreachable for any real board+radius
// this port exercises).
std::vector<int> findNearbyFriendlyHexes(const BattleState& state, int unitIdx, int centerHex, int radius);

// 0043ba70. First own supply hex with positive live VP and Move admission,
// or 99999. The historical name refers to the supply flag, independent of ownership.
int findOwnedObjectiveHex(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                          const AiMapContext& mapCtx);

// ai_DrlFindWeakEnemyObjectiveHexes (00437520): every hex the original's board
// test accepts (originalHexOnMap, 00475620), column-major,
// whose owner (`state.ownerAt`; unowned included) isn't `unitIdx`'s own side,
// with positive combined live VP value (`vpValueAt` side 0 + side 1) and no supply
// flag (.MHX field 18). Occupied hexes qualify too.
// Capped at 2000. Empty without a map.
std::vector<int> findWeakEnemyObjectiveHexes(const BattleState& state, int unitIdx,
                                             const AiMapContext& mapCtx);

// ai_DrlFindNearbyEnemyUnits: up to 20 living enemy-side unit indices within
// `radius` hexes of `centerHex`.
// 00438030 (ranged target list) and 0043ae00 (group-ordering count): no port
// counterpart -- their callers (the ai_DrlRedirect* tree; 004a7460's group member
// sort) are unported (P-8). 00475980/00478310 are dead in the original: their only
// call sites sit in ai_DrlExecuteOrder's action 6/7 branch, which its own entry test
// already diverts to ai_DrlRedirectOrder (P-17, re/notes/ai.md Stage 14 T1).
std::vector<int> findNearbyEnemyUnits(const BattleState& state, int unitIdx, int centerHex, int radius);

// ---- Wave 8 Task H: the three combinators --------------------------------
// APPROXIMATION (owner-ruled): ai_DrlAssignBestScoredHex/
// ai_DrlAssignBestScoredAttackHex/ai_DrlAssignNearestUnusedTarget -- the
// functions that COMBINE a gatherer with its scorer and pick a winner --
// are UNOPENED interiors (ai.md's "REFUTED" section: never traced this
// pass, not merely approximated). These three are this port's own smallest
// defensible combinator over the pinned gatherers+scorers above: gather,
// score every non-capped-out candidate, keep the max, mark it used. Not a
// port of a read function body, because none exists in the export set.

// Cases 8/10/0xb-else's own combinator: best-scoring candidate from
// findNearbyFriendlyHexes(unitIdx, unit's own hex, radius 3 [APPROXIMATION:
// borrowed from FUN_00435480's own radius-3 call to this SAME gatherer --
// FUN_00435480 is a DIFFERENT function on a DIFFERENT call path per ai.md's
// own "REFUTED" section (ai_AssignDefensiveGroupOrder's still-unported
// order==8 escalation, not this redirect), so its radius is a borrowed
// data point, not a proven one]), scored via scoreEngineerHex for a
// class-2 unit or scoreFriendlyHex otherwise. `excludeOwnHex` is the
// literal 0/1 toggle ai.md's table cites (case 8 passes false, case 10
// true; 0xb-else follows case 8's shape per ai.md: "matching value 8/10's
// shape"). `usage` may be null (no cap enforced -- standalone-arm tests).
std::optional<int> bestScoredFriendlyHex(const BattleState& state, int unitIdx,
                                         const SpreadTable& unitTypes, const SpreadTable& weapons,
                                         const AiPrefs& prefs, const AiMapContext& mapCtx,
                                         int globalStrategy, bool excludeOwnHex, AiTargetUsage* usage);

// Case 0xc's own `>=1` branch combinator: best-scoring candidate from
// findWeakEnemyObjectiveHexes, scored via scoreAttackTargetHex.
std::optional<int> bestScoredWeakEnemyObjectiveHex(const BattleState& state, int unitIdx,
                                                   const AiMapContext& mapCtx, AiTargetUsage* usage);

// Case 6's own combinator (and case 0xc's `<1` middle sub-branch, ai.md:
// "the SAME pairing decision-value 6 uses"): nearest (by hex distance from
// the scoring unit's own current hex) unused candidate from
// findNearbyEnemyUnits(unitIdx, centerHex, radius), returning that enemy's
// OWN current hex. `centerHex` is the group's own objectiveHex (ai.md:
// "args include group's +0xc"); `radius` 10 is case 0xc's own pinned value,
// reused here too since decision-value 6's own direct call site pins no
// radius of its own (APPROXIMATION).
std::optional<int> nearestUnusedEnemyTarget(const BattleState& state, int unitIdx, int centerHex,
                                            int radius, AiTargetUsage* usage);

// FUN_00437120/FUN_00437190, PINNED: true if ANY of `hexId`'s 6 neighbors
// carries the gate flags (0x20 OR 0x40) AND one of the structure flags
// (0x100/0x200/0x400/0x800/0x2000), read from the neighbour's terrain word
// MapHex::u2 -- the runtime's per-hex `+0xc` bitfield itself (00437190:10;
// Stage 14 Lane D, the same word terrainEffectSum decomposes). Feeds
// scoreFriendlyHex's own +100 bonus term.
bool hexHasNeighborStructure(const AiMapContext& mapCtx, int hexId);

// ai_DrlEmitGroupOrders' own 13-arm per-unit dispatch (ai.md's table),
// ISOLATED from the phase/posture/Rest-gate machinery that decides WHICH
// `decisionValue` (1..0xd) applies to a given unit -- that selection stays
// inside planAiTurn's own emitForGroup (not exposed: it needs the full
// group/strategy/turn context, ai.md's own "Structure" steps 1-2). Exposed
// so a test can exercise one specific arm (esp. decision-values this port's
// own reduced-scope order propagation never actually reaches end-to-end,
// e.g. 9/10 -- see planAiTurn's own "smallest approximation" citation) and
// so Task 14 can reuse the SAME arm table if it ever needs to re-derive an
// order outside the normal planning pass. nullopt for a decision value with
// no arm (ai.md: NAI_GLOBAL_NONE/99999, phase-1's always-empty default in
// this port -- "no arm, no order").
// `prefs`/`mapCtx`/`usage`/`globalStrategy` (Wave 8 Task H, all defaulted so
// every existing arm-level test keeps compiling): feed the real per-arm
// scorers cases 8/10/0xb-else/0xc/6 now use instead of the uniform
// "combat-line alias" placeholder. Defaulted `prefs=AiPrefs{}`/
// `mapCtx={}`/`usage=nullptr` degrade those five arms to their OLD
// unconditional-Move-to-Combat-Line shape whenever no real candidate scores
// (empty gather, e.g. no map threaded) -- never a crash, matching this
// file's own graceful-degradation convention throughout.
std::optional<AiOrder> emitArmForUnit(const BattleState& state, int unitIdx, int groupIndex,
                                      const AiGroup& group, int decisionValue,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons,
                                      const AiPrefs& prefs = AiPrefs{}, const AiMapContext& mapCtx = {},
                                      int globalStrategy = 0, AiTargetUsage* usage = nullptr);

// ai_CalcMenRatio (0043b250, #118): side a's summed men over side b's, over units and pending
// reinforcements alike, or 1000.0 when b's sum is 0. The strategy test reads menRatio(side, other).
double menRatio(const BattleState& state, int a, int b);

// ---- The planner itself -------------------------------------------------

// ai_DrlSetupTurnOrders (004a6e70), ported: forms `state.currentSide`'s
// groups from scratch this call (ai_DrlResetGroupTable/ai_DrlFormGroups),
// assigns each an order (ai_AssignGroupOrders/ai_AssignDefensiveGroupOrder),
// and emits the per-unit order queue (ai_DrlEmitGroupOrders) plus a
// terminating 0x49 order (ai.md's own "Half-turn pacing" section -- shared
// by both the local and DRL planner paths). Pure: no BattleState mutation,
// no I/O -- `chanceRng` is the ONLY source of nondeterminism, matching
// ai.md/rng.md's own finding that every planner-side `rand()%100` gate
// (strategy flip, HQ/group order-from-change-chance, the hardcoded Rest
// gate) draws from the CRT stream (`rng_RandCrt`, 004df000) -- callers
// should thread the SAME Rng identity real play uses for that stream, not
// the combat/campaign stream (rng.md's stream-1/stream-2 split).
//
// `roster`/`unitTypes`/`weapons` are gamedata-only deps (cwg2_rules' own
// "links gamedata ONLY" convention) -- `roster` specifically for
// formGroups' own org-hierarchy clustering key (see its own citation).
// `totalTurns` is `battleTurnCount`'s own result (gamedata/turn_schedule.h)
// -- threaded in rather than computed here so this file stays decoupled
// from ScenarioInfo/TURNTIME.TXT; needed for the Attack-branch Rest gate's
// own "not the scenario's last turn" condition (ai.md's own pin).
//
// ================= "Smallest approximation" for decision-values
// 6/8/10/0xb-else/0xc (ai.md's own explicit guidance, verbatim: "treat
// cases 6/8/10/0xb-else/0xc's redirect branches as 'Attack via combat line'
// (alias to case 2's ai_DrlBuildCombatLine path) until these are opened")
// =================
// Every one of those five arms normally redirects through a planner-
// exclusive scorer/queue-writer pair (ai_DrlFindNearbyEnemyUnits/
// FriendlyHexes/WeakEnemyObjectiveHexes -> ai_DrlAssignNearestUnusedTarget/
// BestScoredHex/BestScoredAttackHex) whose OWN interiors ai.md leaves
// unopened (the "~12 Assign* sub-helpers" the owner ruled out of the Task
// 12b grind). This port takes ai.md's own suggested port shape literally:
// each of those five decision-values queues Move-to-Combat-Line (action 2,
// the combat-line sentinel target) UNCONDITIONALLY -- NOT gated by
// shouldDigInInstead the way case 2's OWN arm is. ai.md's Task 12 fix round
// pins this explicitly: "every observed re-queued action from this family
// (3, 6, 9) is combat/positioning-adjacent, never Rest or Dig-In" -- so
// aliasing to case 2's gated SHAPE (as opposed to its non-dig-in-branch
// OUTPUT) would import a degrade-to-Dig-In these five arms never have in
// the original. (Fixed Stage 7 playtest Wave 4 Task B: the earlier gated
// alias made virtually every front-line unit dig in, since
// assignGroupOrders defaults to kAttack(6)/kDefend(8).)
// ================= Cross-turn persistence (fix round, reviewer-confirmed
// gap closed) =================
// `previous` is the LAST AiPlan this same side planned (nullptr for the
// side's very first half of the battle). Reviewer read of
// `ai_DrlResetGroupTable`/`ai_DrlFormGroups`/`ai_AssignGroupOrders`'ir own
// bodies, corrected this pass's original (Task 13) framing that groups are
// rebuilt from scratch every call:
//   - `ai_DrlResetGroupTable` zeroes ONLY +0x24 (the per-turn accumulator,
//     not modeled here anyway) for groups 1-49 -- order/posture/membership/
//     `active` all SURVIVE a reset.
//   - `ai_DrlFormGroups` only clusters into slots with `active==0`; nothing
//     ever clears `active` back to 0 -- groups are stable, MULTI-TURN
//     entities, membership included, not re-clustered every call.
//   - `ai_AssignGroupOrders`' unconditional-apply ("had no prior order")
//     branch fires only on the fresh-seed `kNone`/99999 sentinel; a carried
//     group takes the GATED branch instead (revise only if the freshly
//     computed candidate order differs from the standing one, AND
//     `rand()%100 < hqOrderFromGlobalChangeChance` hits) -- this is what
//     makes `hqOrderFromGlobalChangeChance` a LIVE aiprefs consumption site
//     (Task 13's original pass found it structurally dead; that was a
//     correct read of an incomplete design, not of the original).
// `previous == nullptr` reproduces Task 13's original (pre-fix-round)
// behavior EXACTLY -- every group forms fresh, every order applies
// unconditionally, strategy computes fresh every call (see
// calculateGlobalStrategy's own two-path split in the .cpp) -- a
// regression guard: this is genuinely the correct, faithful behavior for a
// side's first half (no prior turn's `g_AiGroupTable`/`g_AiGlobalStrategy`
// exists yet to carry forward).
//
// The strategy layer is stateful the SAME way (`ai_CalculateGlobalStrategy`,
// 0043af20 -- RE-DERIVED DIRECTLY from the decompiled body this pass, not
// just a relayed summary; ai_planner.cpp's own citation on
// computeStrategyCandidate carries the full derivation): only computes a
// strategy from scratch when there's no persisted value (this port's own
// `previous == nullptr` stand-in for the original's `g_AiGlobalStrategy
// [side]==99999` gate -- the real function's own turn-number check
// (`g_CurrentTurn < 2`) is, under this port's own "the untraced
// DAT_007d24f0 hint never fires" approximation, EQUIVALENT to that 99999
// check, not merely an analogous proxy -- see the .cpp's own citation).
// This fresh path is FULLY DETERMINISTIC (no RNG roll anywhere in the real
// function's own 99999 branch) -- a correction from Task 13's original
// (pre-fix-round) implementation, which incorrectly rolled unconditionally
// even on a side's first-ever computation.
//
// Otherwise (a persisted value already exists) it derives a CANDIDATE via
// the same baseline test every call (`g_AiStrategyThisTurn`, the pre-gate
// recompute) and only rolls `changeChance` when that candidate DISAGREES
// with the persisted standing value -- an agreeing candidate is a silent
// no-op, consuming no roll. The original additionally gates the disagree
// branch on an untraced per-side signal (`DAT_007d24f0`) this port does NOT
// chase (bounded, flagged APPROXIMATION at the call site) -- the
// persistence+candidate+disagreement-gate STRUCTURE is exact; only that one
// scalar condition is approximated (assumed always-satisfied).
//
// Task 14's driver owns holding the AiPlan history and threading `previous`
// call to call -- this seam is plain value semantics (AiPlan is copyable),
// no ownership/lifetime contract beyond "valid for the duration of this
// call."
//
// `mapCtx` (Wave 8 Task H, defaulted `{}` -- every pre-existing call site
// keeps compiling unchanged): threaded down into the real per-arm scorers
// (cases 8/10/0xb-else/0xc/6, emitArmForUnit's own citation) for their VP-
// per-hex/terrain terms. A default-constructed (all-null) `mapCtx` degrades
// those five arms to their old uniform Move-to-Combat-Line shape -- this
// file's `computeObjectiveHex`/`bestAdjacentAttackHex`/
// `repositionTargetForClass` stay genuinely ScenarioMap-free as before
// (ai.md's own citations on those three, unchanged); only the NEW scorers
// this task adds read `mapCtx`, since their own pinned formulas are
// unavoidably terrain/VP-dependent (state_BuildTerrainEffects, MapHex::
// list8) in a way the three pre-existing approximations aren't.
AiPlan planAiTurn(const BattleState& state, const Roster& roster, const SpreadTable& unitTypes,
                  const SpreadTable& weapons, const AiPrefs& prefs, int totalTurns, Rng& chanceRng,
                  const AiPlan* previous = nullptr, const AiMapContext& mapCtx = {});

}  // namespace cwg2
