#pragma once

#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules/rule_tables.h"

namespace cwg2 {

// The rout flight and surrender, 00497760 combat_DrlExecuteRetreatOrSurrender (Stage 44, #45).
// Pins: re/export/stage44-evidence/pins-rout-body.md (the body, its callers) and
// pins-rout-target.md (the flee target, the stop hex, the move).

constexpr int kNoFleeTarget = 99999;

// A notice 00497760 raises (pins-rout-body.md §5): body string 255 (early delete), 167 (no-path
// removal) or 257 (fled to the supply train), title 382 "NOTICE" or 383 "WARNING", and 00483e50's
// audience (2 or 3; display routing is #228). `side` is the routed unit's side.
struct RoutNotice {
    int bodyStringId = 0;
    int titleStringId = 0;
    int audience = 0;
    int side = 0;
};

// ---- The flee target (pins-rout-target.md §1-§2) ----

// 00497eb0(col, row, unit): the unit has reached its flee target. Mode 0 or 1 never has; otherwise
// the target (+0xe8) is `hexId` or one of its six neighbours (00474650: -1 off the grid, so
// kNoFleeTarget never matches).
bool fleeTargetReached(const BattleUnit& unit, int hexId, const ScenarioMap& map);

// 004748a0(a, b): b is one of a's neighbours through 004747e0, which gives -1 for a neighbour off
// the original map (00475620). So b = -1 (a partner lifted earlier in the attack, ruling 5) is
// "adjacent" to any hex on the original map's edge.
bool adjacentOnOriginalMap(int aHexId, int bHexId, const ScenarioMap& map);

// 00498650(hq): a hex next to the HQ partner is on the original map and reachable in `reach`. No
// admission test. A null partner (0044acf0's 99999) is false. The partner's hex is its record's
// (BattleState::recordHexId: -1 when trapped earlier in this attack, ruling 5).
bool hqNeighbourReachable(const BattleState& state, const BattleUnit* hq, const FleeReach& reach,
                          const ScenarioMap& map);

// 00498710(hq, unit): the HQ leg's end. Over the partner's six neighbours in direction order, the
// first on the original map that 004dca30(c, r, unit, 0) admits with the strictly lowest reach;
// kNoFleeTarget when none is reachable.
int hqLegEnd(const BattleState& state, const BattleUnit& hq, int unitIdx, const FleeReach& reach,
             const RuleTables& tables);

// 00498810(side, unit) under DEVIATION #225: the unit's side's cheapest supply hex. See the
// definition for the original's latch.
int supplyFleeTarget(const BattleState& state, int unitIdx, const FleeReach& reach, const RuleTables& tables);

// 00497760's blocks C-F (pins-rout-body.md §1): the mode and target re-picks over the decision flood
// `reach`, writing fleeMode / fleeTargetHexId, and the hex the flight's path runs to.
//   C (49799d..497a01): mode 2 re-picks its target (supplyFleeTarget) when the target is unreachable,
//     the unit stands on a hex its side does not own (cell +0x3c of its own hex), or it has none.
//   D (497a18..497a63, entry mode 0 only): mode 1 when the HQ partner exists and a hex next to it is
//     reachable; otherwise mode 2 with a fresh target.
//   E (497a76..497aee): mode 1 aims at hqLegEnd (never stored); no path there -> mode 2, fresh target.
//   F (497af9..497b2e): otherwise the path to the mode-2 target.
// A path exists when 0045d650 finds one: the target is not kNoFleeTarget and its reach is below 99999
// (45d650: 0x1869e < reach fails). A target equal to the unit's own hex is a one-hex path.
struct FleeDecision {
    const BattleUnit* hq = nullptr;  // 0044acf0 (commandingHqUnit), kept for the flight's tail
    bool hqReachable = false;        // 00498650 over the decision flood
    int pathTarget = kNoFleeTarget;  // kNoFleeTarget: no path (block F's two 0045d650 calls failed)
};
FleeDecision decideFleeTarget(BattleState& state, int unitIdx, const FleeReach& reach, const RuleTables& tables);

// 004975e0 after Yes on 0x74. Chooses the persistent mode and prepares
// an ordinary move, origin excluded. A failed withdrawal has no steps.
std::vector<int> withdrawalMovePath(BattleState& state, int unitIdx, const RuleTables& tables);

// 00476e60 (4774a8..47758e): no path queues Dig In. An empty path
// means the unit's own hex is the stop, a valid move command.
std::optional<std::vector<int>> aiMovePath(const BattleState& state, int unitIdx, int target,
                                           const RuleTables& tables);

// ---- The body (pins-rout-body.md §1-§4) ----

// One 00497760 call, for presentation (Stage 44 lane B): which exit it took, and the hexes. The
// clip action 3 (00403650, 497cdc) plays only for kFled inside an attack; the rout voice (45c3f3)
// only when the executor ran (stopHexId != kNoFleeTarget && stopHexId != fromHexId, 497d45..497d68);
// the camera (004b7660) centres on the unit before the walk. stopHexId is 00498000's result, toHexId
// the hex after walkFleePath, `hexes` the hexes that walk stepped into (walkFleePath's `stepped`: the
// executor's per-step centre and the walk voice's length, #260 #262). Appended once per call, in call order.
enum class RoutExit { kFled, kEarlyDelete, kNoPathRemoval };
struct RoutFlight {
    int unitIdx = -1;
    RoutExit exit = RoutExit::kFled;
    int fromHexId = -1;
    int stopHexId = kNoFleeTarget;
    int toHexId = -1;
    std::vector<int> hexes;
    size_t sweepNoticeCount = 0;  // sweep notices belonging to this flight, before the next unit
};

// 00497760's three exits: kEarlyDelete returns -1 (at its flee target on entry: off the field,
// 497855), kNoPathRemoval 0 (half start only, no path: surrendered, 497c85), kFled 1 (the flight,
// which may not move, 497e97). A removal's toHexId is the unit's last hex.
struct RoutFlightResult {
    RoutFlight record;
    // 00494750's supply arm: the flight's 497dad in an attack (counter `mode`), or the no-path
    // removal's 497c21. The caller adds an attack's credit to AttackResult::supplyCaptured[mode].
    int supplyCaptured = 0;
    // An early delete inside an attack: the men 00462190 still reads at the wrapper tail (#224).
    int menBeforeRemoval = 0;
    std::vector<RoutNotice> notices;
};
// 00497760(unit, mode). `attack` is the attack it runs inside (g_AttackInProgress [0x4f2794] set, and
// the flood's two combat hexes); std::nullopt at half start (00497f60). `mode` (p2) has one live effect,
// the Supply cell 497dad credits (body headline 6), so it is the caller's: it adds supplyCaptured to
// that cell.
RoutFlightResult executeRoutFlight(BattleState& state, int unitIdx, std::optional<FleeAttackHexes> attack,
                                   const RuleTables& tables, const StatRollInputs& rolls = {});

// ---- The stop hex (pins-rout-target.md §3) ----

// 00498000(unit, path, n, flee). `path` is 0045d650's buffer: the unit's hex first, then each hex
// stepped into. `mp` is the unit's MP at the call (00497760 has just stored the flight MP). Walks
// the path spending the MP (no 1 -> 0 collapse) and keeps the last hex reached with MP >= 0 and a
// step cost >= 1; then steps back along the path until 004dca30(..., flee) admits. Returns the
// unit's own hex when no step is affordable or the walk-back reaches the start, and kNoFleeTarget
// when a walk-back hex is not on the path (unreachable from the loop above).
// `stepCost(from, to, mp)` is 00414e30(U, D=to, S=from, 0)'s Move (flee 0) or Flee (flee 1)
// entry, with its Attack entry when that is 0 (4980fa..49810d). The original's other callers pass
// flee 0: 00476e60 and 004975e0 through ordinaryMovePath; 00435700 (order 8, #454) and the redirect
// tree's 00438640 and 0043a810 (#17) have no port counterpart (re/notes/ai.md "The remaining stop-hex sites").
using PathStepCost = std::function<int(int fromHexId, int toHexId, int mp)>;
int stopHexAlongPath(const BattleState& state, int unitIdx, std::span<const int> path, int mp,
                     const PathStepCost& stepCost, bool fleeFlag, const RuleTables& tables);
// 00498000(unit, path, n, 1): stopHexAlongPath on fleeStepCost.
int fleeStopHex(const BattleState& state, int unitIdx, std::span<const int> path, int mp, const RuleTables& tables);

}  // namespace cwg2
