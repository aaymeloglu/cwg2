#include "rules/morale_history.h"
#include "rules/movement.h"
#include "rules/spotting.h"
#include "rules/orders.h"  // unitCanChangeFormation

#include <algorithm>
#include <map>
#include <unordered_set>
#include <utility>

#include "rules/combat.h"         // refreshUnitMorale (00467860)
#include "rules/combat_basics.h"  // unitClassOf

namespace cwg2 {

namespace {

// 00414e30 with ZOC enabled. The decision flood uses the moving unit's MP for
// ZOC even when the search budget is larger than its remaining MP.
int moveCostWithZoc(const BattleState& state, const BattleUnit& unit, const SpreadTable& types,
                    const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrain,
                    const TransFxTable& trans, const MoveStepContext& step) {
    const int cost = moveCost(unit, types, map, tileInfo, terrain, trans, step.fromHexId, step.toHexId);
    if (cost <= 0 || cost >= kBlockedMoveCost) return kBlockedMoveCost;
    if (isZocHex(state, unit.side, step.fromHexId, types, map) &&
        isZocHex(state, unit.side, step.toHexId, types, map)) {
        const auto fullMp = configuredUnitFullMp(unit, types);
        if (!fullMp || step.remainingMp < *fullMp ||
            hexDistance(step.toHexId, step.originalOriginHexId) > 1) return kBlockedMoveCost;
    }
    return cost;
}

}  // namespace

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
        if (state.units[size_t(idx)].side != unit.side) {
            // 0045e900 checks occupancy >= 2 even for an unseen stack. A single hidden
            // opponent does not block the flood. The walk stops when contact is made.
            if (state.unitVisible(idx) || state.unitsAt(step.toHexId).size() >= 2) return {};
            continue;
        }
        ++occupants;
        occupantIdx = idx;
    }
    if (occupants >= 2) return {};
    MoveAdmission admission = MoveAdmission::open;
    if (occupants == 1 && !stackPairAllowed(unitStackOf(unit, unitTypes),
            unitStackOf(state.units[size_t(occupantIdx)], unitTypes)))
        admission = MoveAdmission::transitOnly;

    const int cost = moveCostWithZoc(state, unit, unitTypes, map, tileInfo, terrFx, transFx, step);
    if (cost >= kBlockedMoveCost || cost > step.remainingMp) return {};
    return {admission, cost, mpAfterDebit(step.remainingMp, cost)};
}

namespace {

// The move flood's open list, 0045e300 / 0045e340 / 0045e3f0 / 0045e490 (bytes 45e300..45e4ce; addendum A0
// to re/export/stage44-evidence/pins-rout-target.md, rechecked for Stage 49). Records are kept sorted by
// cost; 0045e340's walk (45e34e..45e367) passes every record whose cost is <= the new one (`jg` exits only
// on strictly greater), so a new entry goes after all its equals, and the flood (0045e520) pops the head
// (0045e3f0 on [0x4f40f0]). Equal costs therefore leave in insertion order. Re-queueing a hex (a strictly
// cheaper relaxation: 0045e3f0 then 0045e340) puts it behind the entries already at its new cost. Here: a
// min-queue on (cost, insertion sequence).
class FloodOpenList {
public:
    struct Entry {
        int hexId;
        int cost;
        int pred;
    };
    bool empty() const { return open_.empty(); }
    // 0045e490: the queued cost of `hexId`, if it is queued.
    std::optional<int> queuedCost(int hexId) const {
        const auto it = queued_.find(hexId);
        return it == queued_.end() ? std::nullopt : std::optional<int>(it->second.first);
    }
    // 0045e340, after 0045e3f0 removes `hexId` when it is already queued.
    void push(int hexId, int cost, int pred) {
        if (const auto it = queued_.find(hexId); it != queued_.end()) open_.erase(it->second);
        const std::pair<int, int> key{cost, sequence_++};
        open_.emplace(key, std::pair{hexId, pred});
        queued_[hexId] = key;
    }
    // 0045e3f0 on the head.
    Entry pop() {
        const auto head = open_.begin();
        const Entry e{head->second.first, head->first.first, head->second.second};
        open_.erase(head);
        queued_.erase(e.hexId);
        return e;
    }

private:
    std::map<std::pair<int, int>, std::pair<int, int>> open_;  // (cost, sequence) -> (hex, predecessor)
    std::unordered_map<int, std::pair<int, int>> queued_;      // hex -> its key in open_
    int sequence_ = 0;
};

// Dijkstra over FloodOpenList (#231: equal costs in insertion order, the 0..5 neighbour order of each
// expansion), relaxing strictly cheaper paths. Actual MP travels with each label; zero never expands.
// Transit-only membership is recorded only on accepted relaxation, so the origin's cost-zero label
// cannot be reclassified by a reverse edge.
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

    FloodOpenList open;
    open.push(unit.hexId, 0, unit.hexId);

    while (!open.empty()) {
        const auto [hexId, cost, pred] = open.pop();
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
                open.push(neighborHex, newCost, hexId);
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

namespace {

// 0045c1e0's per-step hex write, for every step of any move (flee or not). Returns whether the step
// submits the 'N' sync. `vpOwnerBefore`, when given, records the hex's previous owner for undo.
bool takeStepHex(BattleState& state, const ScenarioMap& map, int stepHex, int side,
                 std::vector<std::pair<int, std::optional<int>>>* vpOwnerBefore) {
    // Before each owner write (45c7b1 / 45c951) the original tests the cell's owner +0x3c against
    // the mover's side and list8 slot 0, whatever the side (45c736..45c745 / 45c8d8..45c8e8,
    // `test [cell+0x40], 0x7fffffff`). When both hold it builds the 'N' sync (0044c790, byte 3 =
    // 2) and submits it (45c784 / 45c924), and 0044bbd0's entry (44bbd5..44bc04) flushes the
    // pending snapshot, the current 'M': the move cannot be undone (4d1d21).
    const bool submitsN = state.ownerAt(stepHex) != side && (state.vpValueAt(map, stepHex, 0) & 0x7fffffff) != 0;
    // state_ExecuteMoveOrder's VP-hex-ownership writer: unconditional,
    // immediate, every stepped-into hex, no message (orders.md "MOVE
    // EXECUTOR").
    if (vpOwnerBefore) {
        const auto it = state.vpOwner.find(stepHex);
        vpOwnerBefore->emplace_back(stepHex, it == state.vpOwner.end() ? std::optional<int>()
                                                                       : std::optional<int>(it->second));
    }
    state.vpOwner[stepHex] = side;
    // No VP award here (#76): the original's move path writes the owner (and may submit 'N',
    // above), never VP. Held-hex VP comes from the per-half accrual 0045a8a0 (#108) and the board
    // exit 'E' 0044cfa0 (rules/board_exit.h); pins-vp.md §6.1.
    return submitsN;
}

}  // namespace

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
    // A later panel edit, and a later leader replacement (00475450's Yes, #457), are independent
    // of the order being undone.
    entry.before.nameEdit = state.units[size_t(entry.unitIdx)].nameEdit;
    entry.before.leaderIdx = state.units[size_t(entry.unitIdx)].leaderIdx;
    state.units[size_t(entry.unitIdx)] = entry.before;
    state.sortStacksByRoster();  // 4d1d84, including stacks untouched by this order

    for (const auto& [hexId, prevOwner] : entry.vpOwnerBefore) {
        if (prevOwner)
            state.vpOwner[hexId] = *prevOwner;
        else
            state.vpOwner.erase(hexId);
    }
    return true;
}

OrderResult executeMove(BattleState& state, int unitIdx, int toHexId, const RuleTables& tables, UndoStack* undo,
                        const StatRollInputs& rolls) {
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
    return executeMovePath(state, unitIdx, path, tables, undo, rolls);
}

OrderResult executeMovePath(BattleState& state, int unitIdx, std::span<const int> path, const RuleTables& tables,
                            UndoStack* undo,
                            const StatRollInputs& rolls) {
    const auto& [unitTypes, weapons, map, tileInfo, terrFx, transFx] = tables;
    // Preview the entire supplied path before owner, unit, or undo writes. No
    // path search here: attack preflight can later commit the same route.
    const auto preview = previewMovePath(state, unitIdx, path, unitTypes, map, tileInfo, terrFx, transFx);
    if (!preview.result.ok) return preview.result;

    UndoEntry entry;
    entry.unitIdx = unitIdx;
    entry.before = state.units[size_t(unitIdx)];

    BattleUnit& unit = state.units[size_t(unitIdx)];
    // The flood can reach a hidden opponent. Even with a malformed zero spotting range, never
    // insert a mover into the other side's stack. Back off any intervening transit-only cells.
    if (state.fogOfWar) {
        for (size_t i = 0; i < path.size(); ++i) {
            const auto& at = state.unitsAt(path[i]);
            if (at.empty() || state.units[size_t(at.front())].side == unit.side) continue;
            while (i > 0) {
                const auto& prior = state.unitsAt(path[i - 1]);
                if (prior.empty() || stackPairAllowed(unitStackOf(unit, unitTypes),
                        unitStackOf(state.units[size_t(prior.front())], unitTypes))) break;
                --i;
            }
            if (i == 0) return {false, "No path"};
            path = path.first(i);
            break;
        }
    }
    refreshUnitMorale(state, unitIdx, tables);  // 45c218, before any step
    bool submitsN = false;
    int from = unit.hexId;
    int remaining = unit.mp;
    for (const int stepHex : path) {
        applyMarchFatigue(state, unitIdx, from, stepHex, tables, rolls);
        submitsN |= takeStepHex(state, map, stepHex, unit.side, &entry.vpOwnerBefore);
        if (state.fogOfWar)
            remaining = mpAfterDebit(remaining, moveCost(unit, unitTypes, map, tileInfo, terrFx, transFx,
                                                        from, stepHex));
        from = stepHex;
        if (spotOnStep(state, unitIdx, stepHex, tables, /*moraleMove=*/false)) {
            submitsN = true;  // 45cf7a..45cfca: discovery on a legal stop submits N and ends the walk
            break;
        }
    }
    unit.mp = state.fogOfWar ? remaining : preview.resultMp;
    state.stepUnit(unitIdx, from, unitTypes);  // 0045cdd0's place (0045d430)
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
    // move did to its stats; only the trivial-destination return (45cc0a) and a Yes to the board-exit
    // modal (45cb26, #76) skip it. The port asks after this store (rules/board_exit.h); on Yes the
    // unit leaves the roster, so the store it should have skipped is never read. Undo restores the
    // whole record from a snapshot taken at submit, before the executor runs, so `entry.before` keeps
    // the pre-move stat9.
    // The computer's stop in place (45c250..45c267) only has the entry
    // store. issueAiMoveToward handles this before calling applyMovePath.
    refreshUnitMorale(state, unitIdx, tables);
    applyMoveHistory(state, unitIdx, rolls);

    if (undo) {
        undo->push(std::move(entry));
        if (submitsN) undo->clear();  // the 'N' sync committed the move (above)
    }
    return {true, ""};
}

bool unitCanStillAct(const BattleState& state, int unitIdx, const RuleTables& tables) {
    const auto& [unitTypes, weapons, map, tileInfo, terrFx, transFx] = tables;
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return false;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int mp = unit.mp;
    if (mp == 0) return false;
    const auto affordable = [mp](int cost) { return cost > 0 && cost <= mp; };
    const auto ownHex = [&](int TerrFxRow::*field, TerrainModContext ctx) {
        return terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, field, ctx).total;
    };
    if (affordable(ownHex(&TerrFxRow::attack, TerrainModContext{weaponIntCol(unit, weapons, "Range", 0)}))) return true;
    if (affordable(ownHex(&TerrFxRow::form, {}))) return true;
    const auto [col, row] = hexColRow(unit.hexId);
    for (const auto& [nCol, nRow] : hexNeighbors(col, row)) {
        if (!inMapBounds(map, nCol, nRow)) continue;  // 00474650 uses the full grid
        const MoveStepContext step{unit.hexId, hexIdOf(nCol, nRow), unit.hexId, mp};
        // 0044a670 asks 00414e30 for cost alone. Routed status and a full
        // friendly stack can block a real move without making the unit spent.
        if (enemyOccupied(state, unit.side, step.toHexId)) continue;
        const int cost = moveCostWithZoc(state, unit, unitTypes, map, tileInfo, terrFx, transFx, step);
        if (cost < kBlockedMoveCost && affordable(cost)) return true;
    }
    return false;
}

bool closeUnitOrder(BattleState& state, int unitIdx, const RuleTables& tables) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return false;
    if (unitCanStillAct(state, unitIdx, tables)) return false;
    state.units[size_t(unitIdx)].mp = 0;
    return true;
}

// ---- The rout flight's movement (Stage 44, #45; pins-rout-target.md §4 and its addendum) ----

namespace {

// 00415420, the cost to reach (never expand) an enemy in a Move flood.
// Even a terminal hex counts towards the HQ reachability probe (00498650).
int enemyEntryCost(BattleUnit unit, int from, int to, const RuleTables& t) {
    const auto& [types, weapons, map, tiles, terrain, trans] = t;
    const TerrainModContext ctx{weaponIntCol(unit, weapons, "Range", 0)};
    const auto attack = [&] {
        return terrainEffectSum(unit, types, map, tiles, terrain, trans, to, &TerrFxRow::attack, ctx).total;
    };
    int cost = attack();
    if (cost < 1 && unitCanChangeFormation(unit, types)) {
        const int form = terrainEffectSum(unit, types, map, tiles, terrain, trans, from, &TerrFxRow::form).total;
        unit.formation = 1;
        cost = attack();
        if (cost > 0) cost += form;
    }
    return cost > 0 ? cost : kBlockedMoveCost;
}

// 0045e900. A voluntary withdrawal and the AI use Move (flee=0), the rout and retreat use Flee.
int decisionEdgeCost(const BattleState& state, int unitIdx, int fromHexId, int toHexId, int zocMp,
                     const RuleTables& tables, std::optional<FleeMode> flee) {
    for (const int hex : {toHexId, fromHexId}) {
        const auto [col, row] = hexColRow(hex);
        if (!originalHexOnMap(tables.map, col, row)) return kBlockedMoveCost;
    }
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::vector<int>& occupants = state.unitsAt(toHexId);
    if (!occupants.empty() && state.units[size_t(occupants.front())].side != unit.side) {
        if (flee) return kBlockedMoveCost;
        if (enemyOccupied(state, unit.side, toHexId)) return enemyEntryCost(unit, fromHexId, toHexId, tables);
    }
    if (isNavalClass(unitClassOf(unit, tables.unitTypes)) && !occupants.empty()) return kBlockedMoveCost;
    if (occupants.size() > 1) return kBlockedMoveCost;
    if (!flee)
        return moveCostWithZoc(state, unit, tables.unitTypes, tables.map, tables.tileInfo, tables.terrFx,
                               tables.transFx, {fromHexId, toHexId, unit.hexId, zocMp});
    const int cost = fleeStepCost(state, unitIdx, fromHexId, toHexId, zocMp, tables, *flee).flee;
    return cost > 0 ? cost : kBlockedMoveCost;
}

// 0045e520 (45e612..45e8ce). The decision floods keep raw
// costs beyond the unit's MP, without collapsing a remainder of 1.
//   - Budget -1 is UNITTYPE MP when flee is set (45e612..45e659).
//   - A popped hex takes its cost and predecessor (45e70d, 45e713). An enemy-occupied one is not
//     expanded (45e742).
//   - Each direction 0..5 (00474650): +0xa0 holds MP - cost so far for the 0045e900 call (45e785..45e794,
//     restored 45e7f3); during an attack a step into either combat hex costs 99999 (45e7c0..45e7d9).
//   - A step is kept when cost so far + step <= budget (45e7ec). A queued hex is replaced (removed and
//     queued again) only by a strictly lower cost (45e81e); an unqueued one is queued only if never
//     popped (45e883).
FleeReach floodDecisionRange(const BattleState& state, int unitIdx, int budget, const RuleTables& tables,
                             std::optional<FleeAttackHexes> attack, std::optional<FleeMode> mode,
                             int target = -1) {
    constexpr size_t kHexIds = 100 * 100;
    FleeReach reach;
    reach.cost.assign(kHexIds, kBlockedMoveCost);
    reach.pred.assign(kHexIds, -1);
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return reach;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    if (!hexAt(tables.map, unit.hexId)) return reach;
    if (budget == -1) budget = configuredUnitFullMp(unit, tables.unitTypes).value_or(0);

    FloodOpenList open;
    open.push(unit.hexId, 0, unit.hexId);  // 45e68a
    while (!open.empty()) {
        const auto [hexId, cost, pred] = open.pop();
        reach.cost[size_t(hexId)] = cost;
        reach.pred[size_t(hexId)] = pred;
        if (hexId == target) break; // Its predecessor chain is final.
        if (enemyOccupied(state, unit.side, hexId)) continue;

        const auto [col, row] = hexColRow(hexId);
        for (const auto& [ncol, nrow] : hexNeighbors(col, row)) {
            if (!inMapBounds(tables.map, ncol, nrow)) continue;  // 00474650 -1; 0045e900 refuses it
            const int next = hexIdOf(ncol, nrow);
            int step = decisionEdgeCost(state, unitIdx, hexId, next, unit.mp - cost, tables, mode);
            if (attack && (next == attack->attackerHex || next == attack->defenderHex)) step = kBlockedMoveCost;
            const int total = cost + step;
            if (total > budget) continue;
            if (const std::optional<int> queued = open.queuedCost(next)) {
                if (total < *queued) open.push(next, total, hexId);
                continue;
            }
            if (reach.cost[size_t(next)] == kBlockedMoveCost) open.push(next, total, hexId);
        }
    }
    return reach;
}

}  // namespace

FleeReach floodFleeRange(const BattleState& state, int unitIdx, int budget, const RuleTables& tables,
                         std::optional<FleeAttackHexes> attack, FleeMode mode) {
    return floodDecisionRange(state, unitIdx, budget, tables, attack, mode);
}

FleeReach floodMoveDecisionRange(const BattleState& state, int unitIdx, int budget, const RuleTables& tables,
                                 int target) {
    return floodDecisionRange(state, unitIdx, budget, tables, std::nullopt, std::nullopt, target);
}

// 0045d650: from `toHexId` back along the predecessors to `fromHexId`. A target of 99999 or one the
// flood did not reach (cost > 99998) gives no path; a broken chain asserts in the original (0x528).
std::vector<int> fleePath(const FleeReach& reach, int fromHexId, int toHexId) {
    if (toHexId == kBlockedMoveCost || reach.costAt(toHexId) >= kBlockedMoveCost) return {};
    std::vector<int> path;
    for (int cur = toHexId; cur != fromHexId; cur = reach.predAt(cur)) {
        if (cur < 0 || path.size() >= reach.pred.size()) return {};
        path.push_back(cur);
    }
    std::reverse(path.begin(), path.end());
    return path;
}

// 0045c1e0(unit, stop, attacking 0, useFlee 1, mode) (raw-45c1e0.txt; addendum; Stage 51 pins P4, P5).
//   - A stop equal to the unit's hex, -1 or 99999 returns at once (45c250..45c267 -> 45cc0a).
//   - Its own path (45c296..45c2b9): 0045d600(unit, from, stop, &n, buf, mode, 1), which floods
//     0045d5d0(unit, 0, budget, mode, 1) with budget -1 (UNITTYPE MP) for the flight and 30 for the retreat
//     (45d601..45d610), the stored MP as ZOC operand, the attack's combat hexes excluded, and extracts the
//     path (0045d650). No path to the stop (n <= 1, 45c37f) goes to 45cb36 and the tail: no step, the stat9
//     store.
//   - Per step i, S = path[i] and D = path[i+1]: cost = 00414e30's Flee entry in `mode` (45c4b7..45c51b).
//     The loop's own zero, both S and D ZOC and MP < UNITTYPE MP (45c52f..45c5a9, the flight only), is not
//     repeated here: 00414e30 has already zeroed Flee for the same S, D and MP. A zero-cost step is skipped,
//     not a stop: the refusal sound, then the loop goes on to the next pair (45c5ab..45c5d2 -> 45c975 ->
//     45ca62 -> 45ca8a), with the unit left behind on its hex. On the executor's own path it cannot happen
//     (the flood has refused every step the walk would zero; addendum), but it is the loop's rule.
//   - The flight: MP - cost < 0 stops (45c5d7..45c5ef); otherwise the MP is debited (45c617). The retreat
//     skips both (45c5d7, 45c608 / 45c620 on the fifth argument). Either way an MP of 1 then collapses to 0
//     (45c659..45c66a), 0045cdd0 moves the unit onto D (its +0x8c, which the next 00414e30 measures ZOC
//     distance from), and D takes the owner write (takeStepHex).
//   - Only a flight inside combat takes march fatigue (45c620).
//   - 45c2c2 calls 0045d060, the AI MP stash. Not ported: it is -1 whenever a flight or retreat runs, and
//     otherwise restores the AI unit's own MP unchanged (ai.md "The MP stash [0x4fd4d4]", #237).
//   - The 'N' sync's one port effect is to flush the undo stack (executeMovePath); a flight pushes no
//     undo entry, so the result is not used.
//   - stat9: 00467860 is stored at entry (45c218 / 45c22d) and at the tail (45cbaf / 45cbc7), the join of
//     every exit through 45cb64; a trivial stop returns at 45cc0a with the entry store as the lasting value.
//   - No board exit: it needs +0xac == 0 (45c9ca), and useFlee skips the modal.
int walkFleePath(BattleState& state, int unitIdx, int stopHexId, const RuleTables& tables,
                 std::optional<FleeAttackHexes> attack, FleeMode mode, std::vector<int>* stepped,
                 const StatRollInputs& rolls) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return -1;
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const int origin = unit.hexId;
    refreshUnitMorale(state, unitIdx, tables);
    const bool retreat = mode == FleeMode::kRetreat;
    std::vector<int> path;
    if (stopHexId != origin && stopHexId != -1 && stopHexId != kBlockedMoveCost) {
        constexpr int kRetreatBudget = 30;  // 0x1e, 45d610
        const FleeReach reach = floodFleeRange(state, unitIdx, retreat ? kRetreatBudget : -1, tables, attack, mode);
        path = fleePath(reach, origin, stopHexId);
    }
    int from = origin;
    for (const int to : path) {
        const int cost = fleeStepCost(state, unitIdx, from, to, unit.mp, tables, mode).flee;
        if (cost != 0) {
            if (retreat) {
                if (unit.mp == 1) unit.mp = 0;  // 45c665, ungated
            } else {
                if (unit.mp - cost < 0) break;
                if (attack) applyMarchFatigue(state, unitIdx, from, to, tables, rolls);
                unit.mp = mpAfterDebit(unit.mp, cost);
            }
            const bool stop = spotOnStep(state, unitIdx, to, tables, /*moraleMove=*/retreat || attack.has_value());
            state.stepUnit(unitIdx, to, tables.unitTypes);  // 0045cdd0 (45c6e6 / 45c884)
            takeStepHex(state, tables.map, to, unit.side, nullptr);
            if (stepped) stepped->push_back(to);
            if (stop) break;
        }
        from = to;
    }
    refreshUnitMorale(state, unitIdx, tables);
    return unit.hexId;
}

}  // namespace cwg2
