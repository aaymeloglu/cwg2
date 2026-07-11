#include "rules/movement.h"

#include <algorithm>
#include <array>
#include <queue>
#include <utility>

#include "gamedata/spread.h"

namespace cwg2 {

namespace {

// Safe hexId -> MapHex lookup (col*100+row encoding, map.cpp's own
// column-major storage: index = col*ysize+row, matching every other reader
// in this codebase -- map_renderer.cpp's renderTerrain/renderUnits use the
// identical formula). nullptr on any out-of-bounds hexId rather than UB;
// rules/ never throws during play.
const MapHex* hexAt(const ScenarioMap& map, int hexId) {
    const int col = hexId / 100;
    const int row = hexId % 100;
    if (col < 0 || col >= map.info.xsize || row < 0 || row >= map.info.ysize) return nullptr;
    const size_t idx = size_t(col) * size_t(map.info.ysize) + size_t(row);
    if (idx >= map.hexes.size()) return nullptr;
    return &map.hexes[idx];
}

// The six neighbors of (col,row) in this game's own staggered layout
// (battle/hex_geometry.h's absX/absY: x=kXPitch*col, y=kYHalf*(row*2+
// (col&1)) -- ODD columns sit half a cell lower, "odd-q offset" in the
// standard hex-grid vocabulary). Duplicated here rather than included from
// battle/hex_geometry.h: `cwg2_rules` links PUBLIC `cwg2_gamedata` ONLY
// (the plan's own library-layering rule, engine/CMakeLists.txt) and cannot
// depend on `cwg2_battle`. This is pure combinatorial geometry algebraically
// derived from HexGeometry's own pinned absX/absY formulas (not a new
// invented fact) -- see this function's own derivation, worked by hand,
// in the Task 8 session notes; a future refactor could promote hex-topology
// math into gamedata/ to remove this small duplication.
std::array<std::pair<int, int>, 6> neighborsOf(int col, int row) {
    if ((col & 1) == 0) {
        return {{{col, row - 1}, {col, row + 1}, {col + 1, row - 1}, {col + 1, row}, {col - 1, row - 1},
                {col - 1, row}}};
    }
    return {{{col, row - 1}, {col, row + 1}, {col + 1, row}, {col + 1, row + 1}, {col - 1, row},
            {col - 1, row + 1}}};
}

// state_IsEnemyOccupiedHex-equivalent (0045d950, orders.md "Stacking gate"):
// true iff `hexId` holds at least one occupant whose side differs from
// `side`. Occupants of one hex are always the same side (map_renderer.cpp's
// own comment), so the first occupant speaks for the whole stack.
bool isEnemyOccupied(const BattleState& state, int hexId, int side) {
    const std::vector<int>& occ = state.unitsAt(hexId);
    return !occ.empty() && state.units[size_t(occ[0])].side != side;
}

// The step-legality gate this task's own brief pins: an enemy-occupied hex
// is NEVER a legal move destination (Task 10 owns attacking it); a
// friendly hex already at the 2-unit stacking cap is blocked; otherwise the
// real terrain cost applies. Returns kBlockedMoveCost for either blocking
// case.
int stepCost(const BattleState& state, const BattleUnit& unit, const SpreadTable& unitTypes,
            const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
            int toHexId) {
    if (isEnemyOccupied(state, toHexId, unit.side)) return kBlockedMoveCost;
    if (state.unitsAt(toHexId).size() >= 2) return kBlockedMoveCost;
    return moveCost(unit, unitTypes, map, tileInfo, terrFx, toHexId);
}

// Shared Dijkstra core for legalMoves/computeMovePath: `prev` (optional)
// receives the cheapest-path predecessor of every non-origin reached hex,
// so computeMovePath can walk it backward from `toHexId` without a second
// search.
std::unordered_map<int, int> floodFillMoveRange(const BattleState& state, int unitIdx,
                                                const SpreadTable& unitTypes, const ScenarioMap& map,
                                                const TileInfoTable& tileInfo,
                                                const TerrFxTable& terrFx,
                                                std::unordered_map<int, int>* prev) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    std::unordered_map<int, int> reached;
    reached[unit.hexId] = 0;

    using QItem = std::pair<int, int>;  // (cost, hexId), min-heap via greater<>
    std::priority_queue<QItem, std::vector<QItem>, std::greater<QItem>> pq;
    pq.push({0, unit.hexId});

    while (!pq.empty()) {
        const auto [cost, hexId] = pq.top();
        pq.pop();
        const auto it = reached.find(hexId);
        if (it != reached.end() && cost > it->second) continue;  // stale queue entry

        const int col = hexId / 100;
        const int row = hexId % 100;
        for (const auto& [ncol, nrow] : neighborsOf(col, row)) {
            if (ncol < 0 || ncol >= map.info.xsize || nrow < 0 || nrow >= map.info.ysize) continue;
            const int neighborHex = ncol * 100 + nrow;
            const int c = stepCost(state, unit, unitTypes, map, tileInfo, terrFx, neighborHex);
            if (c >= kBlockedMoveCost) continue;
            const int newCost = cost + c;
            if (newCost > unit.mp) continue;  // can't afford this whole step
            const auto existing = reached.find(neighborHex);
            if (existing == reached.end() || newCost < existing->second) {
                reached[neighborHex] = newCost;
                if (prev) (*prev)[neighborHex] = hexId;
                pq.push({newCost, neighborHex});
            }
        }
    }
    return reached;
}

}  // namespace

int moveCost(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
            const TileInfoTable& tileInfo, const TerrFxTable& terrFx, int toHexId) {
    const MapHex* hex = hexAt(map, toHexId);
    if (!hex) return kBlockedMoveCost;

    const auto mask = effectiveTerrFxMask(*hex, tileInfo);
    if (!mask) return kBlockedMoveCost;
    const auto terrainId = terrFxIdForBit(*mask);
    if (!terrainId) return kBlockedMoveCost;

    if (unit.unitTypeIdx < 0) return kBlockedMoveCost;
    const int classCol = findColumn(unitTypes, "Class");
    const int unitClass = cellIntAt(unitTypes, unit.unitTypeIdx, classCol, -1);
    if (unitClass < 0) return kBlockedMoveCost;

    const TerrFxRow* row = terrFx.find(*terrainId, unitClass, unit.formation);
    if (!row) return kBlockedMoveCost;
    // NEGATIVE "Move" values are real, shipped data (found running this
    // port against the actual corpus, not RE-pinned in advance): TERRFX.TXT
    // id 13 (River) carries Move=-50 for most infantry-shaped classes
    // (class 2/Engineer and several artillery classes instead get 0 or a
    // small positive value -- a sensible "can't ford a river on foot but
    // engineers/certain classes can" split). A LITERAL negative cost would
    // both be nonsensical as MP spend and break Dijkstra's non-negative-
    // edge assumption (this port's own flood-fill hung indefinitely against
    // real BULL1 data before this fix, re-improving the same hexes'
    // distances forever through a river-hex cycle). Treated as impassable
    // -- the only reading consistent with both the shipped data's own shape
    // (a small set of large-magnitude negative outliers, not a smooth
    // negative range) and ordinary tactical sense.
    if (row->move < 0) return kBlockedMoveCost;
    return row->move;
}

std::unordered_map<int, int> legalMoves(const BattleState& state, int unitIdx,
                                        const SpreadTable& unitTypes, const ScenarioMap& map,
                                        const TileInfoTable& tileInfo, const TerrFxTable& terrFx) {
    return floodFillMoveRange(state, unitIdx, unitTypes, map, tileInfo, terrFx, nullptr);
}

std::vector<int> computeMovePath(const BattleState& state, int unitIdx, const SpreadTable& unitTypes,
                                 const ScenarioMap& map, const TileInfoTable& tileInfo,
                                 const TerrFxTable& terrFx, int toHexId) {
    std::unordered_map<int, int> prev;
    const std::unordered_map<int, int> reached =
        floodFillMoveRange(state, unitIdx, unitTypes, map, tileInfo, terrFx, &prev);
    if (reached.find(toHexId) == reached.end()) return {};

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

    for (const auto& [hexId, prevOwner] : entry.vpOwnerBefore) {
        if (prevOwner)
            state.vpOwner[hexId] = *prevOwner;
        else
            state.vpOwner.erase(hexId);
    }
    return true;
}

OrderResult executeMove(BattleState& state, int unitIdx, int toHexId, const SpreadTable& unitTypes,
                        const ScenarioMap& map, const TileInfoTable& tileInfo,
                        const TerrFxTable& terrFx, UndoStack* undo) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size())
        return {false, ""};

    const std::vector<int> path = computeMovePath(state, unitIdx, unitTypes, map, tileInfo, terrFx, toHexId);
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

    BattleUnit unit = state.units[size_t(unitIdx)];  // working copy; committed via moveUnit at the end
    for (const int stepHex : path) {
        const int cost = moveCost(unit, unitTypes, map, tileInfo, terrFx, stepHex);
        unit.mp -= cost;
        // state_ExecuteMoveOrder's VP-hex-ownership writer: unconditional,
        // immediate, every stepped-into hex, no message (orders.md "MOVE
        // EXECUTOR").
        const auto it = state.vpOwner.find(stepHex);
        entry.vpOwnerBefore.emplace_back(stepHex, it == state.vpOwner.end()
                                                      ? std::optional<int>()
                                                      : std::optional<int>(it->second));
        state.vpOwner[stepHex] = unit.side;
    }

    state.units[size_t(unitIdx)].mp = unit.mp;
    state.moveUnit(unitIdx, toHexId);

    if (undo) undo->push(std::move(entry));
    return {true, ""};
}

}  // namespace cwg2
