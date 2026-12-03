#include "rules/movement.h"

#include <algorithm>
#include <queue>
#include <unordered_set>
#include <utility>

#include "rules/combat.h"         // refreshUnitMorale (00467860)
#include "rules/indirect_fire.h"  // originalHexOnMap (00475620)

namespace cwg2 {

MoveStepPreview evaluateMoveStep(const BattleState& state, int unitIdx,
    const SpreadTable& unitTypes, const ScenarioMap& map, const TileInfoTable& tileInfo,
    const TerrFxTable& terrFx, const TransFxTable& transFx, const MoveStepContext& step) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {};
    const auto& unit = state.units[size_t(unitIdx)];
    if (!BattleState::occupiesBoard(unit) || !hexAt(map, unit.hexId) ||
        !hexAt(map, step.fromHexId) || !hexAt(map, step.toHexId) ||
        !hexAt(map, step.originalOriginHexId) || step.remainingMp < 0 ||
        !directionToward(step.fromHexId, step.toHexId) || isRouted(unit)) return {};
    // 0045e900 tests both endpoints with 00475620 first (45e90e, 45e928) and returns 99999 when
    // either fails: the last column, the last row and row 0 of odd columns are off the map (#49).
    for (const int hex : {step.fromHexId, step.toHexId}) {
        const auto [col, row] = hexColRow(hex);
        if (!originalHexOnMap(map, col, row)) return {};
    }

    // 0045e900 enemy/cap-two transit admission precedes the owner's
    // destination-only Stack-pair rule. The immutable index still contains
    // the mover at its command origin; it is not a second occupant.
    int occupants = 0;
    int occupantIdx = -1;
    for (int idx : state.unitsAt(step.toHexId)) {
        if (idx == unitIdx) continue;
        if (idx < 0 || size_t(idx) >= state.units.size()) return {};
        if (state.units[size_t(idx)].side != unit.side) return {};
        ++occupants;
        occupantIdx = idx;
    }
    if (occupants >= 2) return {};
    MoveAdmission admission = MoveAdmission::open;
    if (occupants == 1 && !stackPairAllowed(unitStackOf(unit, unitTypes),
            unitStackOf(state.units[size_t(occupantIdx)], unitTypes)))
        admission = MoveAdmission::transitOnly;

    const int cost = moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx,
                              step.fromHexId, step.toHexId);
    if (cost <= 0 || cost >= kBlockedMoveCost) return {};
    // 00414e30: compare destination with roster origin, NOT this edge's
    // source. Fixed command origin and actual MP intentionally remove the
    // original flood/executor inconsistencies documented in orders.md T1.
    if (isZocHex(state, unit.side, step.fromHexId, unitTypes, map) &&
        isZocHex(state, unit.side, step.toHexId, unitTypes, map)) {
        const auto fullMp = configuredUnitFullMp(unit, unitTypes);
        if (!fullMp || step.remainingMp < *fullMp ||
            hexDistance(step.toHexId, step.originalOriginHexId) > 1) return {};
    }
    if (cost > step.remainingMp) return {};
    return {admission, cost, mpAfterDebit(step.remainingMp, cost)};
}

namespace {

// Dijkstra ranks raw cost then hex ID, relaxing strictly cheaper paths.
// Actual MP travels with each label; zero never expands. Transit-only
// membership is recorded only on accepted relaxation, so the origin's
// cost-zero label cannot be reclassified by a reverse edge.
struct FloodFillResult {
    std::unordered_map<int, int> reached;
    std::unordered_set<int> transitOnly;
    std::unordered_map<int, int> remainingMp;  // the MP left on each reached hex's cheapest label
};

FloodFillResult floodFillMoveRange(const BattleState& state, int unitIdx,
                                   const SpreadTable& unitTypes, const ScenarioMap& map,
                                   const TileInfoTable& tileInfo,
                                   const TerrFxTable& terrFx, const TransFxTable& transFx,
                                   std::unordered_map<int, int>* prev, bool strictStacking = false) {
    FloodFillResult result;
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return result;
    const BattleUnit& unit = state.units[size_t(unitIdx)];

    // Stage 10 Task 9, [RE 0045bd70:30]: a routed unit (outcomeCode==2) gets
    // NO flood-fill run at all -- not even its own origin hex seeded --
    // matching movement.h's own legalMoves citation on why an EMPTY map
    // (rather than a single-origin-hex reading the original's own hard
    // block never produces) is this port's chosen "nothing reachable"
    // shape. Both legalMoves and computeMovePath (this function's only two
    // callers) inherit this via the shared core.
    if (isRouted(unit) || !BattleState::occupiesBoard(unit) ||
        !hexAt(map, unit.hexId) || unit.mp < 0) return result;

    result.reached[unit.hexId] = 0;
    std::unordered_map<int, int>& remainingMp = result.remainingMp;
    remainingMp[unit.hexId] = unit.mp;

    using QItem = std::pair<int, int>;  // (cost, hexId), min-heap via greater<>
    std::priority_queue<QItem, std::vector<QItem>, std::greater<QItem>> pq;
    pq.push({0, unit.hexId});

    while (!pq.empty()) {
        const auto [cost, hexId] = pq.top();
        pq.pop();
        const auto it = result.reached.find(hexId);
        if (it != result.reached.end() && cost > it->second) continue;  // stale queue entry

        const int mp = remainingMp.at(hexId);
        if (mp == 0) continue;
        const auto [col, row] = hexColRow(hexId);
        for (const auto& [ncol, nrow] : hexNeighbors(col, row)) {
            if (!inMapBounds(map, ncol, nrow)) continue;
            const int neighborHex = hexIdOf(ncol, nrow);
            if (strictStacking) {  // 0045e900 with DAT_004f40f8 = 1: any friendly occupant blocks
                const std::vector<int>& occ = state.unitsAt(neighborHex);
                if (!occ.empty() && state.units[size_t(occ[0])].side == unit.side) continue;
            }
            const auto ev = evaluateMoveStep(state, unitIdx, unitTypes, map, tileInfo, terrFx,
                                              transFx, {hexId, neighborHex, unit.hexId, mp});
            if (ev.admission == MoveAdmission::blocked) continue;
            const int newCost = cost + ev.terrainCost;
            const auto existing = result.reached.find(neighborHex);
            if (existing == result.reached.end() || newCost < existing->second) {
                result.reached[neighborHex] = newCost;
                remainingMp[neighborHex] = ev.resultMp;
                if (prev) (*prev)[neighborHex] = hexId;
                pq.push({newCost, neighborHex});
                if (ev.admission == MoveAdmission::transitOnly) result.transitOnly.insert(neighborHex);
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

std::unordered_map<int, int> strictStackingMoveRange(const BattleState& state, int unitIdx,
                                                     const SpreadTable& unitTypes, const ScenarioMap& map,
                                                     const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                                     const TransFxTable& transFx) {
    return floodFillMoveRange(state, unitIdx, unitTypes, map, tileInfo, terrFx, transFx, nullptr,
                              /*strictStacking=*/true)
        .remainingMp;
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

MovePathPreview previewMovePath(const BattleState& state, int unitIdx,
    std::span<const int> path, const SpreadTable& unitTypes, const ScenarioMap& map,
    const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx) {
    MovePathPreview preview;
    preview.result = {false, "No path"};
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return preview;
    const auto& unit = state.units[size_t(unitIdx)];
    if (isRouted(unit)) {
        preview.result.reason = kRoutedMoveRefusal;
        return preview;
    }
    if (!BattleState::occupiesBoard(unit) || !hexAt(map, unit.hexId) || path.empty()) return preview;
    std::unordered_set<int> seen{unit.hexId};
    int from = unit.hexId;
    int mp = unit.mp;
    int rawCost = 0;
    for (size_t i = 0; i < path.size(); ++i) {
        const int to = path[i];
        if (!seen.insert(to).second) return preview;
        const auto step = evaluateMoveStep(state, unitIdx, unitTypes, map, tileInfo,
                                           terrFx, transFx, {from, to, unit.hexId, mp});
        if (step.admission == MoveAdmission::blocked ||
            (i + 1 == path.size() && step.admission == MoveAdmission::transitOnly)) return preview;
        rawCost += step.terrainCost;
        mp = step.resultMp;
        from = to;
    }
    preview.result = {true, ""};
    preview.originHexId = unit.hexId;
    preview.destinationHexId = path.back();
    preview.path.assign(path.begin(), path.end());
    preview.terrainCost = rawCost;
    preview.resultMp = mp;
    preview.executionDebit = unit.mp - mp;
    return preview;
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
    if (!entry.originOrderBefore.empty())
        state.applyHexOrder(entry.before.hexId, entry.originOrderBefore);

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

OrderResult executeMove(BattleState& state, int unitIdx, int toHexId, const RuleTables& tables, UndoStack* undo) {
    const auto& [unitTypes, weapons, map, tileInfo, terrFx, transFx] = tables;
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
    return executeMovePath(state, unitIdx, path, tables, undo);
}

OrderResult executeMovePath(BattleState& state, int unitIdx, std::span<const int> path, const RuleTables& tables,
                            UndoStack* undo) {
    const auto& [unitTypes, weapons, map, tileInfo, terrFx, transFx] = tables;
    // Preview the entire supplied path before VP, unit, or undo writes. No
    // path search here: attack preflight can later commit the same route.
    const auto preview = previewMovePath(state, unitIdx, path, unitTypes, map, tileInfo, terrFx, transFx);
    if (!preview.result.ok) return preview.result;

    UndoEntry entry;
    entry.unitIdx = unitIdx;
    entry.before = state.units[size_t(unitIdx)];
    entry.originOrderBefore = state.unitsAt(entry.before.hexId);
    entry.vpAccruedBefore = state.vpAccrued;
    entry.vpHexValueBefore = state.vpHexValue;

    const BattleUnit& unit = state.units[size_t(unitIdx)];
    for (const int stepHex : preview.path) {
        // state_ExecuteMoveOrder's VP-hex-ownership writer: unconditional,
        // immediate, every stepped-into hex, no message (orders.md "MOVE
        // EXECUTOR").
        const auto it = state.vpOwner.find(stepHex);
        const bool alreadyOurs = it != state.vpOwner.end() && it->second == unit.side;
        entry.vpOwnerBefore.emplace_back(stepHex, it == state.vpOwner.end()
                                                      ? std::optional<int>()
                                                      : std::optional<int>(it->second));
        state.vpOwner[stepHex] = unit.side;

        // Stage 6 Task 12 -- a VP award on every ownership FLIP. PORT-ONLY:
        // the original's move path has no capture award. 0044cfa0, once read
        // as the capture, is the board exit 'E' behind modal 0x76 (Stage 28
        // pins), and held-hex VP comes from the per-half accrual 0045a8a0
        // (#108). This stays as a stand-in until #76 / #108 replace it.
        // Fires only when ownership actually flips to this side
        // (`!alreadyOurs`), so a unit cannot farm a hex it sits on. The award is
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

    state.units[size_t(unitIdx)].mp = preview.resultMp;
    state.moveUnit(unitIdx, preview.destinationHexId);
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

    // 0045c1e0 stores 00467860 into the mover's +0x7c twice (#104). The tail store (45cbaf / 45cbc7)
    // is the join of every path through 45cb64, so it reads the unit's final hex and whatever the
    // move did to its stats; only the trivial-destination return (45cc0a) and the 'E' board exit
    // (45cb35, #76) skip it. Undo restores the whole record from a snapshot taken at submit, before
    // the executor runs, so `entry.before` keeps the pre-move stat9.
    // 45cc0a, where the entry store would be the lasting value, is taken when the destination is the
    // current hex, -1 or 99999 (45c250..45c267). No caller reaches it: 44d4e0 passes only validated
    // destinations, 497d68 is guarded by != 99999 and != the current hex (497d45..497d59), and 44d78b
    // moves to a found hex other than the unit's own (retreatOrDestroy's guard).
    // Not ported (#112): the entry store (45c218 / 45c22d, unconditional, at the origin hex). Its only
    // reader before the tail store is the march-fatigue pair's difficulty-2 arm (0045e100 45e1ee,
    // 0045df00 45e004; called per step at 45c633 / 45c644), which is not ported either, so here the
    // tail store would overwrite it unread.
    refreshUnitMorale(state, unitIdx, tables);

    if (undo) undo->push(std::move(entry));
    return {true, ""};
}

}  // namespace cwg2
