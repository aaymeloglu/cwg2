#include "rules/los.h"

#include <algorithm>
#include <cstdlib>

#include "rules/movement.h"

namespace cwg2 {
namespace {
int axialOf(int col, int row, int mapCols) {  // 00434190
    return (mapCols % 2 != 0) ? (mapCols - col - 1) / 2 + row : (mapCols - col) / 2 + row;
}
int rowOf(int col, int axial, int mapCols) {  // 004341e0 (C truncating division)
    return (mapCols % 2 != 0) ? (col - mapCols + 1) / 2 + axial : (col - mapCols) / 2 + axial;
}
int axialDistance(int dc, int da) {  // 00434150
    if ((dc >= 0 || da >= 0) && (dc < 1 || da < 1)) return std::max(std::abs(dc), std::abs(da));
    return std::abs(dc + da);
}
int roundDivHalfAway(int num, int den) {  // 00475250 over (i*delta)/N, den > 0 (P-6)
    return num >= 0 ? (2 * num + den) / (2 * den) : -((2 * -num + den) / (2 * den));
}
int signOf(int v) { return v == 0 ? 1 : (v > 0 ? 1 : -1); }  // 004752b0
int gcdLike(int dc, int da) {  // 00433db0
    if (dc == 0 || da == 0) return 0;
    const int a = std::abs(dc), b = std::abs(da);
    if (a % b == 0) return b;
    if (b % a == 0) return a;
    for (int c = std::max(a, b) / 2; c >= 2; --c)
        if (a % c == 0 && b % c == 0) return c;
    return 1;
}
bool crossesVertices(int dc, int da, int g) {  // 00433f30
    if (g < 1) return false;
    const int a = std::abs(dc), b = std::abs(da);
    if (signOf(da) == signOf(dc) && ((a + b) / g) % 2 == 1) return false;
    if (signOf(da) != signOf(dc) && a % 2 == 0 && (b / g) % 2 == 1 && a < b) return false;
    if (signOf(da) != signOf(dc) && b % 2 == 0 && (a / g) % 2 == 1 && b < a) return false;
    return true;
}
bool vertexDirection(int dc, int da) { return 2 * dc + da == 0 || da == dc || dc + 2 * da == 0; }  // 00434050
// 00433750 (unused sixth parameter dropped): true = visible.
bool proportionalVisible(int high, int b, int low, int d1, int d2) {
    if (d2 == 0 || d1 == 0) return true;
    if (high == b) return !(d2 <= (b - low) * d1);
    const int p5 = (high - b) * d2;
    const int p4 = (b - low) * d1;
    return !(p4 - p5 != 0 && p5 <= p4);
}
}  // namespace

int losHexDistance(int fromHexId, int toHexId, int mapCols) {
    const int c0 = fromHexId / 100, c1 = toHexId / 100;
    return axialDistance(c1 - c0, axialOf(c1, toHexId % 100, mapCols) - axialOf(c0, fromHexId % 100, mapCols));
}

std::vector<LosLineEntry> buildLosLine(int fromHexId, int toHexId, int mapCols) {
    std::vector<LosLineEntry> line;
    const int c0 = fromHexId / 100, r0 = fromHexId % 100;
    const int a0 = axialOf(c0, r0, mapCols);
    const int dc = toHexId / 100 - c0;
    const int da = axialOf(toHexId / 100, toHexId % 100, mapCols) - a0;
    const int n = axialDistance(dc, da);
    const auto push = [&](int colIdx, int axial, bool spine) {  // 00433e30
        const int col = c0 + roundDivHalfAway(dc * colIdx, n);
        line.push_back({col, rowOf(col, axial, mapCols), spine, false});
    };
    const auto axialAt = [&](int i) { return a0 + roundDivHalfAway(da * i, n); };
    for (int i = 1; i <= n; ++i) push(i, axialAt(i), false);
    if (n % 2 == 1 || dc == 0 || da == 0 || dc + da == 0) return line;
    if (vertexDirection(dc, da)) {
        for (int i = 1; i <= n; i += 2) {
            line[size_t(i - 1)].skipped = true;
            push(std::abs(dc) <= std::abs(da) ? i - 1 : i, axialAt(i), true);
            if (std::abs(dc) < std::abs(da))
                push(i, axialAt(i), true);
            else
                push(i, a0 + (da * i) / n, true);  // truncating, 004337d0 local_14 / N
        }
        return line;
    }
    const int g = gcdLike(dc, da);
    if (!crossesVertices(dc, da, g)) return line;
    const int step = n / (2 * g);
    for (int k = 1, i = step; k <= 2 * g; ++k, i += step) {
        if (k % 2 == 0) continue;
        line[size_t(i - 1)].skipped = true;
        const bool sameSign = signOf(da) == signOf(dc);
        push(i, axialAt(sameSign ? i - 1 : i), false);
        if (sameSign || std::abs(dc) <= std::abs(da))
            push(i - 1, axialAt(i), false);
        else
            push(i, axialAt(i - 1), false);
    }
    return line;
}

bool losHexBlocks(const MapHex& hex, const TransFxTable& transFx) {
    // 00414750(hex+0xc): MapHex::u2 verbatim, NOT effectiveTerrFxMask (P-9).
    const TransFxRow* row = transFx.find(uint32_t(hex.u2));
    return row && row->losBlock;
}

bool losHexToHex(int fromHexId, int toHexId, const ScenarioMap& map, const TransFxTable& transFx) {
    const int mapCols = map.info.xsize;
    const int n = losHexDistance(fromHexId, toHexId, mapCols);
    if (n < 2) return true;
    const MapHex* from = hexAt(map, fromHexId);
    const MapHex* to = hexAt(map, toHexId);
    if (!from || !to) return true;  // port bound: no data, never invent a block
    const int high = std::max(from->elevGrid, to->elevGrid);
    const int low = std::min(from->elevGrid, to->elevGrid);
    const int hiHex = high == from->elevGrid ? fromHexId : toHexId;
    const int loHex = hiHex == fromHexId ? toHexId : fromHexId;
    const std::vector<LosLineEntry> line = buildLosLine(fromHexId, toHexId, mapCols);
    const auto height = [&](const LosLineEntry& e, bool& known) {
        const MapHex* h = hexAt(map, e.col * 100 + e.row);
        known = h != nullptr;
        return h ? h->elevGrid + (losHexBlocks(*h, transFx) ? 1 : 0) : 0;
    };
    for (size_t i = 0; i < line.size(); ++i) {
        const LosLineEntry& e = line[i];
        if (e.skipped) continue;
        const int id = e.col * 100 + e.row;
        const int d1 = losHexDistance(hiHex, id, mapCols), d2 = losHexDistance(loHex, id, mapCols);
        if (d1 == 0 || d2 == 0) continue;
        bool known = false;
        const int b = height(e, known);
        if (!known) continue;
        if (!e.spine) {
            if (high < b) return false;
            if (low < b && !proportionalVisible(high, b, low, d1, d2)) return false;
            continue;
        }
        const bool visible = !(high < b) && !(low < b && !proportionalVisible(high, b, low, d1, d2));
        ++i;  // the spine partner (assert gLosHex[i].spine == true, 00433440:0x9f)
        if (visible || i >= line.size()) continue;
        const LosLineEntry& p = line[i];
        const int b2 = height(p, known);
        if (!known) continue;
        const int pid = p.col * 100 + p.row;
        if (high < b2) return false;
        if (low < b2 && !proportionalVisible(high, b2, low, losHexDistance(hiHex, pid, mapCols),
                                             losHexDistance(loHex, pid, mapCols)))
            return false;
    }
    return true;
}

bool losBetweenSorted(int hexA, int hexB, const ScenarioMap& map, const TransFxTable& transFx) {
    return losHexToHex(std::min(hexA, hexB), std::max(hexA, hexB), map, transFx);
}

bool losUnitToHex(const BattleState& state, int unitIdx, int targetHexId, const ScenarioMap& map,
                  const TransFxTable& transFx) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return true;
    return losBetweenSorted(state.units[size_t(unitIdx)].hexId, targetHexId, map, transFx);
}

}  // namespace cwg2
