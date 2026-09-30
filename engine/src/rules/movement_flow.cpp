#include "rules/movement.h"

#include <algorithm>
#include <queue>
#include <unordered_set>
#include <utility>

#include "rules/movement_internal.h"

namespace cwg2 {

namespace {

// state_IsEnemyOccupiedHex-equivalent (0045d950, orders.md "Stacking gate"):
// true iff `hexId` holds at least one occupant whose side differs from
// `side`. Occupants of one hex are always the same side (map_renderer.cpp's
// own comment), so the first occupant speaks for the whole stack.
bool isEnemyOccupied(const BattleState& state, int hexId, int side) {
    const std::vector<int>& occ = state.unitsAt(hexId);
    return !occ.empty() && state.units[size_t(occ[0])].side != side;
}

// Stage 10 Task 2b -- the classification point this task's own brief asks
// for: `blocked` is a hex NO move may ever enter, transit or endpoint alike
// -- exactly the original's own `state_MoveStepLegalCost` (0045e900,
// orders.md:183-189) admission gate (enemy-occupied, or already at the
// 2-unit stacking cap), plus `moveCost`'s own kBlockedMoveCost (impassable
// terrain -- a seed outside [1,19], etc., movement.h's own citation),
// folded in here so callers have ONE exit test regardless of which rule
// refused the hex. `transitOnly` is a real, enterable hex (the terrain cost
// in `cost` applies to stepping across it) that `stackPairAllowed` refuses
// as a DESTINATION -- Andy's 2026-09-09 ruling, movement.h's own
// `legalMoves` citation on why this is an ENDPOINT-only refusal, not part
// of the original's own transit gate. `open` is neither.
enum class StepAdmission { blocked, transitOnly, open };

struct StepEval {
    StepAdmission admission = StepAdmission::blocked;
    int cost = kBlockedMoveCost;  // meaningless (kBlockedMoveCost) when admission == blocked
};

// One flood-fill EDGE, `fromHexId` -> `toHexId`: occupancy admission first
// (the original's own COMPLETE transit gate -- enemy-occupied/cap-2 -- runs
// before the owner-ruled pair check, matching state_MoveStepLegalCost's own
// occupancy-only shape), then the real terrain cost. SOFTENED per spec
// review (Task 10 predecessor's own citation, carried forward unchanged):
// the ORIGINAL doesn't necessarily hard-block an enemy-occupied hex at the
// ORDINARY-move level -- state_ComputeHexMoveCost's own param_4==0
// (non-attack-approach) branch routes through an UNTRACED alternate-cost
// function, FUN_00415420, before the ZOC/enemy checks this hard-block
// covers; this port's simpler "never" may not be exactly what the original
// does near an enemy -- flagged for whoever traces FUN_00415420.
StepEval evalStep(const BattleState& state, const BattleUnit& unit, const SpreadTable& unitTypes,
                  const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                  const TransFxTable& transFx, int fromHexId, int toHexId) {
    if (isEnemyOccupied(state, toHexId, unit.side)) return {};
    const std::vector<int>& occ = state.unitsAt(toHexId);
    if (occ.size() >= 2) return {};
    StepAdmission admission = StepAdmission::open;
    if (occ.size() == 1 && !stackPairAllowed(unitStackOf(unit, unitTypes),
                                              unitStackOf(state.units[size_t(occ[0])], unitTypes))) {
        admission = StepAdmission::transitOnly;
    }
    const int cost = moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, fromHexId, toHexId);
    if (cost >= kBlockedMoveCost) return {};
    return {admission, cost};
}

// Shared Dijkstra core for legalMoves/computeMovePath: `reached` includes
// every hex affordably reachable within the unit's MP, INCLUDING
// transit-only hexes (a path may freely step across one -- see `evalStep`'s
// own citation); `transitOnly` names the subset of `reached` (never the
// origin) that `evalStep` marked `StepAdmission::transitOnly` --
// legalMoves excludes these from its own returned map, computeMovePath
// refuses them as a `toHexId`. `prev` (optional) receives the cheapest-path
// predecessor of every non-origin reached hex, so computeMovePath can walk
// it backward from `toHexId` without a second search.
//
// BUG FIX (own re-derivation this pass, caught by the AI seat's own "0x72
// adjacent-retry" test regressing): `transitOnly` membership must be
// recorded ONLY inside the SAME relaxation branch that actually accepts
// `neighborHex`'s new cost, never unconditionally on every edge examined --
// the origin hex is ALWAYS a self-occupied "friendly hex with exactly one
// occupant" (the mover itself) from the perspective of any neighbor
// stepping back into it, and `stackPairAllowed(x, x)` refuses a nonzero
// Stack against itself, so an EARLIER unconditional-insert version of this
// function classified every unit's own origin hex as `transitOnly` on the
// first neighbor-of-a-neighbor edge examined back into it (even though
// that edge never actually improves `reached[origin]`, already seeded at
// the true-minimum cost 0) -- silently erasing the origin from
// `legalMoves`' own returned map for every mover with Stack>0. Gating the
// insert on the relaxation actually firing is also THE reason no
// re-classification/erase is ever needed on a later, cheaper relaxation of
// the same hex: `StepAdmission` depends only on `neighborHex`'s own
// occupancy (mover Stack + occupant Stack), never on which edge/source
// reached it, so every accepted relaxation of the SAME hex agrees on the
// SAME classification by construction.
struct FloodFillResult {
    std::unordered_map<int, int> reached;
    std::unordered_set<int> transitOnly;
};

FloodFillResult floodFillMoveRange(const BattleState& state, int unitIdx,
                                   const SpreadTable& unitTypes, const ScenarioMap& map,
                                   const TileInfoTable& tileInfo,
                                   const TerrFxTable& terrFx, const TransFxTable& transFx,
                                   std::unordered_map<int, int>* prev) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    FloodFillResult result;

    // Stage 10 Task 9, [RE 0045bd70:30]: a routed unit (outcomeCode==2) gets
    // NO flood-fill run at all -- not even its own origin hex seeded --
    // matching movement.h's own legalMoves citation on why an EMPTY map
    // (rather than a single-origin-hex reading the original's own hard
    // block never produces) is this port's chosen "nothing reachable"
    // shape. Both legalMoves and computeMovePath (this function's only two
    // callers) inherit this via the shared core.
    if (isRouted(unit)) return result;

    result.reached[unit.hexId] = 0;

    using QItem = std::pair<int, int>;  // (cost, hexId), min-heap via greater<>
    std::priority_queue<QItem, std::vector<QItem>, std::greater<QItem>> pq;
    pq.push({0, unit.hexId});

    while (!pq.empty()) {
        const auto [cost, hexId] = pq.top();
        pq.pop();
        const auto it = result.reached.find(hexId);
        if (it != result.reached.end() && cost > it->second) continue;  // stale queue entry

        const auto [col, row] = detail::hexColRow(hexId);
        for (const auto& [ncol, nrow] : hexNeighbors(col, row)) {
            if (ncol < 0 || ncol >= map.info.xsize || nrow < 0 || nrow >= map.info.ysize) continue;
            const int neighborHex = ncol * 100 + nrow;
            const StepEval ev =
                evalStep(state, unit, unitTypes, map, tileInfo, terrFx, transFx, hexId, neighborHex);
            if (ev.admission == StepAdmission::blocked) continue;
            const int newCost = cost + ev.cost;
            if (newCost > unit.mp) continue;  // can't afford this whole step
            const auto existing = result.reached.find(neighborHex);
            if (existing == result.reached.end() || newCost < existing->second) {
                result.reached[neighborHex] = newCost;
                if (prev) (*prev)[neighborHex] = hexId;
                pq.push({newCost, neighborHex});
                // Gated on THIS branch, not unconditionally -- see the BUG FIX citation above (~:186).
                if (ev.admission == StepAdmission::transitOnly) result.transitOnly.insert(neighborHex);
            }
        }
    }
    return result;
}

}  // namespace

std::unordered_map<int, int> legalMoves(const BattleState& state, int unitIdx,
                                        const SpreadTable& unitTypes, const ScenarioMap& map,
                                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                        const TransFxTable& transFx) {
    FloodFillResult result =
        floodFillMoveRange(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, nullptr);
    // Stage 10 Task 2b: a transit-only hex is a real, reachable hex a path
    // may step ACROSS, but never a legal DESTINATION -- excluded from this
    // function's own returned map (movement.h's own citation on the
    // transit/endpoint split and its shading-divergence disclosure).
    for (const int hexId : result.transitOnly) result.reached.erase(hexId);
    return result.reached;
}

std::vector<int> computeMovePath(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                                 const ScenarioMap& map, const TileInfoTable& tileInfo,
                                 const TerrFxTable& terrFx, const TransFxTable& transFx, int toHexId) {
    std::unordered_map<int, int> prev;
    const FloodFillResult result =
        floodFillMoveRange(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, &prev);
    if (result.reached.find(toHexId) == result.reached.end()) return {};
    // Stage 10 Task 2b: `toHexId` itself must not be transit-only -- it may
    // be a real hex a LONGER path steps across, but it is never a legal
    // path ENDPOINT (movement.h's own `computeMovePath` citation).
    if (result.transitOnly.count(toHexId) != 0) return {};

    std::vector<int> path;
    int cur = toHexId;
    const int originHex = state.units[size_t(unitIdx)].hexId;
    while (cur != originHex) {
        path.push_back(cur);
        const auto it = prev.find(cur);
        if (it == prev.end()) break;  // shouldn't happen if reached.find succeeded above
        cur = it->second;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

bool UndoStack::undoLast(BattleState& state) {
    if (entries_.empty()) return false;
    UndoEntry entry = std::move(entries_.back());
    entries_.pop_back();

    if (entry.unitIdx < 0 || size_t(entry.unitIdx) >= state.units.size()) return true;
    // moveUnit first (keeps unitsByHex_ coherent), THEN the plain struct
    // assignment restores every other field (mp, formation, men, ...);
    // hexId gets overwritten again with the same value moveUnit already set.
    if (state.units[size_t(entry.unitIdx)].hexId != entry.before.hexId)
        state.moveUnit(entry.unitIdx, entry.before.hexId);
    state.units[size_t(entry.unitIdx)] = entry.before;

    // Roll back the VP-point award(s) this action made (Task 12) before the
    // vpOwner flips, so a captured-VP-hex move undoes cleanly.
    state.vpAccrued = entry.vpAccruedBefore;
    state.vpHexValue = entry.vpHexValueBefore;

    for (const auto& [hexId, prevOwner] : entry.vpOwnerBefore) {
        if (prevOwner)
            state.vpOwner[hexId] = *prevOwner;
        else
            state.vpOwner.erase(hexId);
    }
    return true;
}

OrderResult executeMove(BattleState& state, int unitIdx, int toHexId, const SpreadTable& unitTypes,
                        const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                        const TransFxTable& transFx, UndoStack* undo) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size())
        return {false, ""};

    // [RE 0045bd70:30] state_ValidateMoveOrder's own FIRST check, before any
    // path work -- defensive re-check here (floodFillMoveRange's own gate
    // already makes computeMovePath return empty for a routed unit, so the
    // generic "No path" branch below would ALSO refuse it) matching the
    // original's own check ORDER and giving the real rejection-modal text
    // (movement.h's own kRoutedMoveRefusal citation) rather than the
    // generic empty-path message. `state` is untouched -- no path computed.
    if (isRouted(state.units[size_t(unitIdx)])) return {false, kRoutedMoveRefusal};

    const std::vector<int> path =
        computeMovePath(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, toHexId);
    if (path.empty()) {
        // orders.md "Legality": state_ValidateMoveOrder plays the "No, sir"
        // rejection voice on ANY failure (no path, insufficient MP,
        // stacking/enemy block) -- this port's own audio plumbing doesn't
        // exist yet (Stage 6 Task 8 research: no AppContext SFX field, no
        // one-shot sound player anywhere in engine/src/ -- MusicPlayer is
        // loop-only), so the rejection is silent + this reason string for
        // the message strip, matching this task's own brief ("if
        // unmappable, comment + silent").
        return {false, "No path"};
    }

    UndoEntry entry;
    entry.unitIdx = unitIdx;
    entry.before = state.units[size_t(unitIdx)];
    entry.vpAccruedBefore = state.vpAccrued;
    entry.vpHexValueBefore = state.vpHexValue;

    BattleUnit unit = state.units[size_t(unitIdx)];  // working copy; committed via moveUnit at the end
    int prevHex = unit.hexId;  // the unit's real origin; updated to each stepped-into hex below
    for (const int stepHex : path) {
        const int cost = moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx, prevHex, stepHex);
        unit.mp -= cost;
        // [RE 0045c1e0_state_ExecuteMoveOrder.c:153-155] the quirk "MP == 1
        // -> 0" after EVERY step -- not a rounding artifact, the original
        // writes it unconditionally once per step regardless of the cost
        // that produced it.
        if (unit.mp == 1) unit.mp = 0;
        prevHex = stepHex;
        // state_ExecuteMoveOrder's VP-hex-ownership writer: unconditional,
        // immediate, every stepped-into hex, no message (orders.md "MOVE
        // EXECUTOR").
        const auto it = state.vpOwner.find(stepHex);
        const bool alreadyOurs = it != state.vpOwner.end() && it->second == unit.side;
        entry.vpOwnerBefore.emplace_back(stepHex, it == state.vpOwner.end()
                                                      ? std::optional<int>()
                                                      : std::optional<int>(it->second));
        state.vpOwner[stepHex] = unit.side;

        // Stage 6 Task 12 -- the VP-POINT award on the CAPTURE EVENT
        // (input_ApplyOrgCaptureCommand, 0044cfa0). Fires only when
        // ownership actually FLIPS to this side (`!alreadyOurs`): re-entering
        // a hex this side already holds is not a fresh capture, so it earns
        // nothing (state.md's capture-driven, no-passive-tick model -- this
        // is what stops a unit from farming a hex it sits on). The award is
        // the hex's own .MHX field-8 per-side value (MapHex::list8[side]);
        // non-VP hexes carry list8 == {0,0} (99.6% of the corpus), so the
        // award self-gates to VP hexes without a separate "is this an org
        // marker" test. Added to BOTH accumulators in the same step, exactly
        // as the writer does (state.vpAccrued == g_BattleVpBySide,
        // state.vpHexValue == g_VpHexValueBySide; battle_state.h's own
        // citations). Sign is NOT clamped: mhx.md documents genuine negative
        // field-8 entries and the original writer's `+=` is unconditional --
        // a penalty hex subtracts, faithfully.
        if (!alreadyOurs) {
            if (const MapHex* h = hexAt(map, stepHex)) {
                if (unit.side >= 0 && size_t(unit.side) < h->list8.size()) {
                    const size_t s = size_t(unit.side);
                    awardVp(state, int(s), h->list8[s]);
                }
            }
        }
    }

    state.units[size_t(unitIdx)].mp = unit.mp;
    state.moveUnit(unitIdx, toHexId);
    // BattleUnit::movedThisHalf's own citation (battle_state.h, Task 8.5):
    // gates the end-turn bulk-resupply pass.
    state.units[size_t(unitIdx)].movedThisHalf = true;
    // A unit that MOVES clears its dug-in state (Stage 6 playtest pass 5 item 4):
    // input_ApplyMoveCommand (0044d4e0:22) writes `dugInFlags = 0` on the moved
    // unit -- entrenchment does not survive relocation. Both the shovel marker
    // (map_renderer.cpp keys off BattleUnit::dugIn) and the Prepared-cover
    // firepower term (combat.cpp firePowerCore) follow this flag, so clearing it
    // here un-digs the mover for both. The pre-move value is preserved in
    // `entry.before` above, so an undo restores dug-in along with the position.
    state.units[size_t(unitIdx)].dugIn = false;
    // BattleUnit::outcomeCode is left untouched here (Stage 10 Task 9): the
    // gate above already guarantees a routed (outcomeCode==2) unit can
    // never reach this point, so there is nothing to clear -- the prior
    // "a completed move clears outcomeCode" compensating deviation (GH #20)
    // is gone now that the original's own hard block is ported. A
    // RETREATED (outcomeCode==1) unit that completes a move keeps that
    // value (battle_state.h's own citation: only sweepRoutedUnitsForRally's
    // automatic rally, and Task 11's still-unported manual Rally, ever
    // write 0).

    if (undo) undo->push(std::move(entry));
    return {true, ""};
}

}  // namespace cwg2
