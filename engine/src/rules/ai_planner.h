#pragma once

#include <optional>
#include <vector>

#include "gamedata/aiprefs.h"
#include "gamedata/game_set.h"
#include "rules/battle_state.h"
#include "rules/rng.h"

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
// escalation, two scorer functions) are replaced with the smallest
// defensible substitute ai.md's own text suggests, each cited individually.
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
}  // namespace AiAction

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
// hex). // APPROXIMATION (owner-ruled, ai.md's own scorer FUN_004369e0 is
// UNOPENED): this port's own scorer is "distance to the nearest enemy unit,
// lower is better" (closing the gap toward a fight) -- a defensible stand-in
// matching the function's own documented ROLE ("picks a target hex" for an
// attack-postured unit that isn't yet in range), not a guess at
// FUN_004369e0's actual arithmetic. "Passable"/"not already in range" are
// approximated as "on-board and not currently occupied by a friendly unit at
// the 2-stacking cap" -- movement legality/terrain cost isn't threaded
// through this pure helper (no SpreadTable/ScenarioMap dependency, matching
// this file's own gamedata-only-via-Roster/weapons footprint).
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
std::optional<AiOrder> emitArmForUnit(const BattleState& state, int unitIdx, int groupIndex,
                                      const AiGroup& group, int decisionValue,
                                      const SpreadTable& unitTypes, const SpreadTable& weapons);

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
AiPlan planAiTurn(const BattleState& state, const Roster& roster, const SpreadTable& unitTypes,
                  const SpreadTable& weapons, const AiPrefs& prefs, int totalTurns, Rng& chanceRng,
                  const AiPlan* previous = nullptr);

}  // namespace cwg2
