#include "rules/movement.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "assets/parse_util.h"
#include "gamedata/spread.h"
#include "rules/movement_internal.h"

namespace cwg2 {

// True hex (cube/axial) distance on the staggered col*100+row grid -- the
// SAME distance metric canAttackHex's own range check, the return-fire reach
// gate, retreat-hex ordering, and the AI planner/driver's own reach probes
// all share (this function's own long-standing DRY citation below, unchanged
// by this fix). Hoisted unchanged to movement in Stage 13 Task 4.
// Originally promoted to combat.h (Stage 7 Task 13): the AI planner's own
// countEnemiesWithinRange/bestAdjacentAttackHex helpers (rules/ai_planner.cpp,
// ai.md's ai_DrlCountEnemiesWithinRange/ai_DrlBestAdjacentAttackHex) need the
// identical distance metric, and the project's DRY directive rules out a
// second copy.
//
// REWRITTEN (Wave 5 Task D, investigator pin): the prior formula --
// `max(|dc|, |dr| + |dc|/2)`, `dc`/`dr` the raw absolute column/row deltas --
// is NOT a hex distance; it's a "diamond" (Chebyshev-ish) approximation that
// silently drops information at odd column-delta parities. The original
// (`FUN_00434080` -> `FUN_00434190` axial conversion -> `FUN_00434150` cube
// distance, raw-disasm verified, pure integer -- `FUN_00434190`'s own
// `y' = row + (mapWidth-col)/2` cancels `mapWidth` between the two endpoints,
// so a from-scratch, map-width-free axial conversion is the correct port,
// not a re-derivation of that literal formula) reads exactly 1 hex FARTHER
// than this port's old formula on ~33% of anti-diagonal deltas (never
// closer) -- e.g. from (63,36) to (56,40)/(70,40)/(66,42) (real board
// coordinates) the original reads distance 8, the old formula read 7,
// letting artillery (and every other Range>1 weapon, plus the return-fire
// reach gate, retreat-hex search, and AI reach probes) fire/reach 1 hex
// farther than the original on those bearings.
//
// The axial conversion below is derived from THIS port's own ALREADY-
// CORRECTED per-column parity convention -- hexNeighbors' own even/odd-
// column branch (movement.cpp:57-64) and HexGeometry::absY's identical
// stagger (hex_geometry.h:62, `kYHalf * (row*2 + ((col&1)^1))`, even columns
// pushed a half-row lower) -- rather than re-deriving `FUN_00434190`'s own
// mapWidth-keyed formula (which the pin above already notes is unnecessary:
// mapWidth cancels between the two endpoints of any distance, so a
// map-width-free axial conversion keyed on the SAME parity convention this
// port's own hexNeighbors already established is both simpler and
// verifiably equivalent). Setting axial `q = col`, `r = row - (col +
// (col&1))/2` maps EVERY one of hexNeighbors' 6 offset-grid steps, at BOTH
// column parities, to the SAME 6 axial unit vectors {(0,-1),(1,-1),(1,0),
// (0,1),(-1,1),(-1,0)} -- confirmed by direct substitution for all 12
// step/parity combinations (own derivation, not asserted), and cross-checked
// against combat.cpp's own `kOppositeDir` table (each vector's index+3
// mod 6 is its negation, matching `kOppositeDir`'s own rotation). Cube
// distance is then the standard `max(|dq|, |dr|, |dq+dr|)` (the third term
// is `|-(dq+dr)|`, the cube coordinate `ds = -dq-dr`'s own magnitude).
// `combat_test.cpp`'s own "hexDistance(a,b)==1 iff b is a real hexNeighbors(a)
// member" property test is the permanent mutation guard this class of
// silent-approximation bug lacked.
int hexDistance(int fromHexId, int toHexId) {
    const auto axialR = [](int col, int row) { return row - (col + (col & 1)) / 2; };
    const auto [fromCol, fromRow] = detail::hexColRow(fromHexId);
    const auto [toCol, toRow] = detail::hexColRow(toHexId);
    const int dq = toCol - fromCol;
    const int dr = axialR(toCol, toRow) - axialR(fromCol, fromRow);
    return std::max({std::abs(dq), std::abs(dr), std::abs(dq + dr)});
}

// hexId -> (col, row), the col*100+row encoding every reader in this
// codebase shares (map.cpp's own column-major storage). Stage 10 Task 2
// quality-ledger fold S10-1: this exact `id/100, id%100` pair was hand-
// rolled independently at THREE sites in this file (hexAt, directionToward,
// and floodFillMoveRange's per-hex neighbor walk) -- one helper now,
// matching the project's DRY directive.

// Promoted to movement.h (Stage 7 Task 9) -- see that header's own citation.
const MapHex* hexAt(const ScenarioMap& map, int hexId) {
    const auto [col, row] = detail::hexColRow(hexId);
    if (col < 0 || col >= map.info.xsize || row < 0 || row >= map.info.ysize) return nullptr;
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
// function that gates canAttackHex/combat_DrlCanWeAttack's own reach test)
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
    const auto [fromCol, fromRow] = detail::hexColRow(fromHexId);
    const auto [toCol, toRow] = detail::hexColRow(toHexId);
    const auto neighbors = hexNeighbors(fromCol, fromRow);
    for (int d = 0; d < 6; ++d) {
        if (neighbors[size_t(d)] == std::make_pair(toCol, toRow)) return d;
    }
    return std::nullopt;
}

// See movement.h's own citation for both of these -- public linkage (not in
// the anonymous namespace below) since combat.cpp (unitStackOf, the
// defender-slot-ordering use it had first) and turn.cpp (both, the
// reinforcement-arrival lane) need them too.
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

bool isZocHex(const BattleState& state, int side, int hexId,
              const SpreadTable& types, const ScenarioMap& map) {
    if (side < 0 || side > 1 || !hexAt(map, hexId)) return false;
    const auto validIndex = [&](int idx) { return idx >= 0 && size_t(idx) < state.units.size(); };
    const auto enemyOwns = [&](const std::vector<int>& occupants) {
        return !occupants.empty() && validIndex(occupants.front()) &&
               state.units[size_t(occupants.front())].side != side;
    };
    if (enemyOwns(state.unitsAt(hexId))) return true;
    const int zocColumn = findColumn(types, "ZOC");
    const int formColumn = findColumn(types, "Form Change");
    const auto [col, row] = detail::hexColRow(hexId);
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {
        // Check coordinates before encoding: negative rows must not wrap.
        if (nc < 0 || nc >= map.info.xsize || nr < 0 || nr >= map.info.ysize) continue;
        const int neighbor = nc * 100 + nr;
        if (!hexAt(map, neighbor)) continue;
        const auto& occupants = state.unitsAt(neighbor);
        if (!enemyOwns(occupants)) continue;
        for (int idx : occupants) {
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
