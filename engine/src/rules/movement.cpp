#include "rules/movement.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "assets/parse_util.h"
#include "gamedata/spread.h"
#include "rules/los.h"

namespace cwg2 {

// 00434080 uses 00434190/00434150 just like the LOS walk. The map width cancels in the
// axial difference, so the original grid width handles every on-board col*100+row id.
int hexDistance(int fromHexId, int toHexId) {
    const auto [c0, r0] = hexColRow(fromHexId);
    const auto [c1, r1] = hexColRow(toHexId);
    return colRowDistance(c0, r0, c1, r1, 100);
}

// Promoted to movement.h (Stage 7 Task 9) -- see that header's own citation.
bool originalHexOnMap(const ScenarioMap& map, int col, int row) {
    if (col < 0 || row < 0) return false;
    if (row > map.info.ysize - 2 || col > map.info.xsize - 2) return false;
    return !((col & 1) != 0 && row < 1);
}

const MapHex* hexAt(const ScenarioMap& map, int hexId) {
    const auto [col, row] = hexColRow(hexId);
    if (!inMapBounds(map, col, row)) return nullptr;
    const size_t idx = size_t(col) * size_t(map.info.ysize) + size_t(row);
    if (idx >= map.hexes.size()) return nullptr;
    return &map.hexes[idx];
}

// The six neighbors of (col,row), in the ORIGINAL's own direction-index
// order 0-5, matching its OWN game-logic neighbor primitive directly (NOT
// derived from the rendering geometry -- see below).
//
// FIX (Stage 7 Task 9 hex-parity reconciliation, spec-review fix round):
// the prior version of this function derived its deltas from
// `battle/hex_geometry.h`'s OWN (then-unverified) `absY` formula, on the
// assumption that gameplay adjacency must equal rendering adjacency. It
// does, but the PARITY was wrong on both sides (see hex_geometry.h's own
// corrected citation for the full reconciliation) -- this port's
// hexNeighbors used ODD-column offset; the confirmed original uses EVEN.
// Re-derived directly from the ORIGINAL's own game-logic hex-neighbor
// function instead of the rendering formula this time: `FUN_004747e0`
// (used by the rear-attack-direction lookup, the retreat-hex search, and
// artillery scatter) AND `FUN_00474650` (the movement/pathfinding
// flood-fill's OWN neighbor step, `state_FloodFillMoveRange` -- the
// function that gates combat_DrlCanWeAttack's own reach test)
// -- TWO independently decompiled functions sharing a byte-identical
// 18-int lookup table (`{0,1,1,0,-1,-1, -1,0,1,1,1,0, -1,-1,0,1,0,-1}`), no
// FPU/decompiler-elision risk anywhere in either. Column delta =
// `table[dir]` (direction-index only, parity-independent); row delta =
// `table[dir + (col&1)*6 + 6]` (parity-DEPENDENT sub-table select). This
// port's own return order below is now INDEX-FAITHFUL to the original's
// own direction numbering 0-5 (not just set-equal) -- `combat.cpp`'s
// `kOppositeDir` depends on that exact ordering, corrected alongside this.
// Cross-validated against a real captured attack (combat.md's "Dyntrace
// 2026-07-11" / "6931 adjacency" sections): Radford's CavBde ends its move
// at hex 6931, immediately melees Boone's Sharpshooters at hex 7030 -- only
// legal under THIS (even-column) parity, not the prior (odd-column) one.
// Duplicated here rather than included from battle/hex_geometry.h:
// `cwg2_rules` links PUBLIC `cwg2_gamedata` ONLY (the plan's own
// library-layering rule, engine/CMakeLists.txt) and cannot depend on
// `cwg2_battle` -- kept in sync by citation, not by shared code, same as
// before. Public (movement.h, Task 8.5): orders.cpp's own
// friendly-neighbor-count supply gate needs this SAME walk.
std::array<std::pair<int, int>, 6> hexNeighbors(int col, int row) {
    if ((col & 1) == 0) {
        return {{{col, row - 1}, {col + 1, row}, {col + 1, row + 1}, {col, row + 1}, {col - 1, row + 1},
                {col - 1, row}}};
    }
    return {{{col, row - 1}, {col + 1, row - 1}, {col + 1, row}, {col, row + 1}, {col - 1, row},
            {col - 1, row - 1}}};
}

// Promoted to movement.h (Stage 10 Task 1) -- see that header's own
// citation on why this is distinct from combat.cpp's kOppositeDir.
std::optional<int> directionToward(int fromHexId, int toHexId) {
    const auto [fromCol, fromRow] = hexColRow(fromHexId);
    const auto [toCol, toRow] = hexColRow(toHexId);
    const auto neighbors = hexNeighbors(fromCol, fromRow);
    for (int d = 0; d < 6; ++d) {
        if (neighbors[size_t(d)] == std::make_pair(toCol, toRow)) return d;
    }
    return std::nullopt;
}

// See movement.h's own citation for both of these -- public linkage (not in
// the anonymous namespace below) since combat.cpp (unitStackOf, the
// defender-slot-ordering use it had first) and retreat.cpp (admitsUnit, the
// 004dca30 port retreat and reinforcement arrival share) need them too.
int unitStackOf(const BattleUnit& u, const SpreadTable& unitTypes) {
    const int stackCol = findColumn(unitTypes, "Stack");
    return cellIntAt(unitTypes, u.unitTypeIdx, stackCol, -1);
}

bool stackPairAllowed(int moverStack, int occStack) {
    if (moverStack < 0 || occStack < 0) return true;  // unresolved -- never gate, see movement.h
    if (occStack == 0 || moverStack == 0) return false;
    return moverStack != occStack;
}

std::optional<int> configuredUnitFullMp(const BattleUnit& unit, const SpreadTable& types) {
    const std::string cell = cellStringAt(types, unit.unitTypeIdx, findColumn(types, "MP"), "");
    try {
        const int mp = parseInt(cell, "UNITTYPE.MP");
        if (mp > 0) return mp;
    } catch (const std::runtime_error&) {
        // Missing/invalid allotments fail the both-ZOC gate only.
    }
    return std::nullopt;
}

int mpAfterDebit(int mp, int cost) {
    const int remaining = mp - cost;
    return remaining == 1 ? 0 : remaining;
}

bool enemyOccupied(const BattleState& state, int side, int hexId) {
    const std::vector<int>& occupants = state.unitsAt(hexId);
    return !occupants.empty() && state.unitVisible(occupants.front()) &&
           state.units[size_t(occupants.front())].side != side;
}

bool isZocHex(const BattleState& state, int side, int hexId,
              const SpreadTable& types, const ScenarioMap& map) {
    if (side < 0 || side > 1 || !hexAt(map, hexId)) return false;
    const auto validIndex = [&](int idx) { return idx >= 0 && size_t(idx) < state.units.size(); };
    if (enemyOccupied(state, side, hexId)) return true;
    const int zocColumn = findColumn(types, "ZOC");
    const int formColumn = findColumn(types, "Form Change");
    const auto [col, row] = hexColRow(hexId);
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {
        // Check coordinates before encoding: negative rows must not wrap.
        if (!inMapBounds(map, nc, nr)) continue;
        const int neighbor = hexIdOf(nc, nr);
        if (!hexAt(map, neighbor)) continue;
        if (!enemyOccupied(state, side, neighbor)) continue;
        for (int idx : state.unitsAt(neighbor)) {
            if (!validIndex(idx)) continue;
            const auto& unit = state.units[size_t(idx)];
            if (cellIntAt(types, unit.unitTypeIdx, zocColumn, 0) != 0 &&
                (unit.formation == 1 || cellIntAt(types, unit.unitTypeIdx, formColumn, -1) == 0))
                return true;
        }
    }
    return false;
}

}  // namespace cwg2
