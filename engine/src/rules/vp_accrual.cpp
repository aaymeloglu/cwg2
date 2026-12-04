#include "rules/vp_accrual.h"

#include <algorithm>

#include "rules/combat_basics.h"  // ceilAwaySlack
#include "rules/los.h"            // colRowDistance
#include "rules/movement.h"       // hexAt, hexColRow, hexIdOf

namespace cwg2 {

namespace {

// 45a9d9: the drift's enemy radius.
constexpr int kDriftEnemyRadius = 5;
// 45aa12: the per-half increment cap.
constexpr int kDriftIncrementCap = 5;
// 45aa20..45aa25: a slot whose new value passes 100 is set to 50.
constexpr int kDriftOverflow = 100;
constexpr int kDriftOverflowValue = 50;

}  // namespace

bool enemyOccupantWithin(const BattleState& state, const ScenarioMap& map, int owner, int hexId, int radius) {
    const auto [col, row] = hexColRow(hexId);
    const int cols = map.info.xsize, rows = map.info.ysize;
    // 45aa70..45ab8d: column outer, row inner, the box clamped to [0, cols-1] x [0, rows-1].
    for (int c = std::max(col - radius, 0); c <= std::min(col + radius, cols - 1); ++c) {
        for (int r = std::max(row - radius, 0); r <= std::min(row + radius, rows - 1); ++r) {
            const std::vector<int>& occupants = state.unitsAt(hexIdOf(c, r));
            if (occupants.empty()) continue;                                 // +0x60 > 0 (45ab22)
            if (colRowDistance(c, r, col, row, cols) > radius) continue;     // 45ab30..45ab3c
            if (state.units[size_t(occupants.front())].side != owner) return true;  // +0x50 side (45ab3e..45ab59)
        }
    }
    return false;
}

void driftHexVp(BattleState& state, const ScenarioMap& map, int hexId, int side, bool dayHalf) {
    if (!dayHalf) return;  // 45a963..45a977: TURNTIME column 2 != 0
    const MapHex* hex = hexAt(map, hexId);
    if (!hex || supplyFlagSum(*hex) != 0) return;  // 45a9a1..45a9ae
    const int owner = state.ownerAt(hexId);
    if (owner == kUnownedHex) return;  // 45a9b4..45a9bd
    std::array<int, 2> pair = state.vpPairAt(map, hexId);
    if (pair[0] + pair[1] <= 0) return;  // 45a9c9..45a9d3
    if (owner != side) return;  // both branches change nothing unless the ending side owns it (45a9f4, 45aa40)
    if (enemyOccupantWithin(state, map, owner, hexId, kDriftEnemyRadius)) {
        // 45a9fc..45aa25: fild list8[side]; fmul dword [0x5811a8]; fstp qword; 00475280. The int x float
        // product is exact in x87 and rounds once to double, as double(v) * double(hold) does here.
        int& v = pair[size_t(side)];
        v += std::min(ceilAwaySlack(double(v) * double(state.vpRules.hold)), kDriftIncrementCap);
        if (v > kDriftOverflow) v = kDriftOverflowValue;
    } else {
        for (int& v : pair) v = std::max(v - 1, 0);  // 45aa4d..45aa54
    }
    if (pair != state.vpPairAt(map, hexId)) state.setVpPair(hexId, pair);
}

void accrueHeldHexVp(BattleState& state, const ScenarioMap& map, int side, bool dayHalf) {
    if (side != 0 && side != 1) return;
    // 45a8a3..45a948: column outer, row inner.
    for (int col = 0; col < map.info.xsize; ++col) {
        for (int row = 0; row < map.info.ysize; ++row) {
            const int hexId = hexIdOf(col, row);
            const MapHex* hex = hexAt(map, hexId);
            if (!hex || supplyFlagSum(*hex) != 0) continue;  // 45a8e5..45a8ea
            driftHexVp(state, map, hexId, side, dayHalf);   // 45a8f3
            if (state.ownerAt(hexId) != side) continue;       // 45a8fb
            // 45a900..45a911: the post-drift value, unrounded int adds, no value gate. awardVp is the
            // [0x7d0fb0] / [0x4ec1a4] pair; [0x7d0fb8] is accrual's alone.
            const int v = state.vpValueAt(map, hexId, side);
            awardVp(state, side, v);
            state.vpFromHexes[size_t(side)] += v;
        }
    }
}

int controlledVpHexValue(const BattleState& state, const ScenarioMap& map, int side) {
    if (side != 0 && side != 1) return 0;
    int sum = 0;
    // 430c70..430cf7: every cell.
    for (int col = 0; col < map.info.xsize; ++col) {
        for (int row = 0; row < map.info.ysize; ++row) {
            const int hexId = hexIdOf(col, row);
            const MapHex* hex = hexAt(map, hexId);
            if (!hex || supplyFlagSum(*hex) > 0 || state.ownerAt(hexId) != side) continue;
            const std::array<int, 2> pair = state.vpPairAt(map, hexId);
            if (pair[0] + pair[1] > 0) sum += pair[size_t(side)];
        }
    }
    return sum;
}

}  // namespace cwg2
