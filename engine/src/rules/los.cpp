#include "rules/los.h"

#include <algorithm>
#include <cstdlib>

#include "rules/combat_basics.h"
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
// 00434100 on raw (col, row) pairs. hexDistance takes col*100+row ids, which cannot
// carry the line builder's off-map row -1 entries (such an id decodes to (col-1, 99)),
// so the walk measures line entries with the original's own col/row form.
int colRowDistance(int c0, int r0, int c1, int r1, int mapCols) {
    return axialDistance(c1 - c0, axialOf(c1, r1, mapCols) - axialOf(c0, r0, mapCols));
}
// 00433eb0/00433ef0: 00475250 over the x87 quotient (i*delta)/N (P-6). roundHalfAway
// (combat.h) is that same 00475250 port; the double quotient is exact enough here
// because a map-sized N keeps it at least 1/(2N) away from any half-integer it is not
// equal to.
int roundDiv(int num, int den) { return roundHalfAway(double(num) / den); }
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

// Elevation of a g_MapHexGrid record the MHX load never wrote: 00412bd0 -> 0049a090
// resets all 100x100 records before every scenario load, and `49a193 mov dword
// [edi+0x38], 5` sets the elevation to 5 (re/notes/combat.md "Walk 00433440").
constexpr int kResetGridElevation = 5;

// Height B that one line entry presents to the walk. 00433440 reads
// g_MapHexGrid[col*100+row] (0x636340 + idx*0xa8: elevation +0x38, terrain word +0xc)
// with no bounds check, and the grid is a fixed 100x100 array. hexAt(map, col*100+row)
// is that same addressing: a row -1 entry decodes to (col-1, 99), and any index off
// this map is a record the load left at its 0049a090 reset (elevation 5, terrain word
// +0xc not written). The port reads that word as 0, as in a fresh process (the grid is
// zero-initialised .data), so it never blocks; a stale word left by a previously
// loaded map in the same original session is NOT reproduced (port bound). On every
// shipped map size (33 sizes, xsize <= 90, ysize <= 98, so (col-1, 99) is always off
// the map) the line builder's off-map entries are only row -1 or row == ysize -- never
// an off-map column, never a negative index -- so every one is a reset record. A
// negative index (the MHX header buffer below the grid) is never produced; it reads
// the reset value too (port bound).
int entryHeight(const LosLineEntry& e, const ScenarioMap& map, const TransFxTable& transFx) {
    const MapHex* h = hexAt(map, hexIdOf(e.col, e.row));
    if (!h) return kResetGridElevation;
    return h->elevGrid + (losHexBlocks(*h, transFx) ? 1 : 0);
}
}  // namespace

std::vector<LosLineEntry> buildLosLine(int fromHexId, int toHexId, int mapCols) {
    std::vector<LosLineEntry> line;
    const auto [c0, r0] = hexColRow(fromHexId);
    const auto [c1, r1] = hexColRow(toHexId);
    const int a0 = axialOf(c0, r0, mapCols);
    const int dc = c1 - c0;
    const int da = axialOf(c1, r1, mapCols) - a0;
    const int n = axialDistance(dc, da);
    line.reserve(size_t(2 * n));  // n main entries plus at most n added ones
    const auto push = [&](int colIdx, int axial, bool spine) {  // 00433e30
        const int col = c0 + roundDiv(dc * colIdx, n);
        line.push_back({col, rowOf(col, axial, mapCols), spine, false});
    };
    const auto axialAt = [&](int i) { return a0 + roundDiv(da * i, n); };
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

// 00433440. Endpoints are ordered high/low by elevation; each non-skipped line entry at
// height B (elevation, +1 on a LOS-blocking terrain word) blocks when B > H, or when
// L < B and 00433750's proportional rule fails. A spine pair blocks only when BOTH of
// its entries block: a visible first entry consumes its partner unread. Off-map
// entries read the reset grid record (entryHeight). re/notes/combat.md "Walk 00433440".
bool losHexToHex(int fromHexId, int toHexId, const ScenarioMap& map, const TransFxTable& transFx) {
    if (hexDistance(fromHexId, toHexId) < 2) return true;
    const MapHex* from = hexAt(map, fromHexId);
    const MapHex* to = hexAt(map, toHexId);
    if (!from || !to) return true;  // port bound: no endpoint data, never invent a block
    const int mapCols = map.info.xsize;
    const int high = std::max(from->elevGrid, to->elevGrid);
    const int low = std::min(from->elevGrid, to->elevGrid);
    const int hiHex = high == from->elevGrid ? fromHexId : toHexId;
    const int loHex = hiHex == fromHexId ? toHexId : fromHexId;
    const std::pair<int, int> hi = hexColRow(hiHex), lo = hexColRow(loHex);
    enum class EntryLos { kAtEndpoint, kVisible, kBlocked };
    // One entry's verdict. The d != 0 filter applies to a single entry or a pair's
    // first entry only; a spine partner is judged without it.
    const auto judge = [&](const LosLineEntry& e, bool endpointFilter) {
        const int d1 = colRowDistance(hi.first, hi.second, e.col, e.row, mapCols);
        const int d2 = colRowDistance(lo.first, lo.second, e.col, e.row, mapCols);
        if (endpointFilter && (d1 == 0 || d2 == 0)) return EntryLos::kAtEndpoint;
        const int b = entryHeight(e, map, transFx);
        const bool blocked = high < b || (low < b && !proportionalVisible(high, b, low, d1, d2));
        return blocked ? EntryLos::kBlocked : EntryLos::kVisible;
    };
    const std::vector<LosLineEntry> line = buildLosLine(fromHexId, toHexId, mapCols);
    for (size_t i = 0; i < line.size(); ++i) {
        const LosLineEntry& e = line[i];
        if (e.skipped) continue;
        const EntryLos verdict = judge(e, true);
        if (verdict == EntryLos::kAtEndpoint) continue;
        if (!e.spine) {
            if (verdict == EntryLos::kBlocked) return false;
            continue;
        }
        ++i;  // the spine partner (asserted gLosHex[i].spine == true, 00433440:0x9f)
        if (verdict == EntryLos::kVisible || i >= line.size()) continue;
        if (judge(line[i], false) == EntryLos::kBlocked) return false;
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

AttackRangeMark attackRangeMark(int fromHexId, int hexId, int weaponRange, bool weaponIndirect, bool lineOfFire,
                                const ScenarioMap& map, const TransFxTable& transFx) {
    if (hexDistance(fromHexId, hexId) > weaponRange) return AttackRangeMark::kNone;
    if (!lineOfFire || losBetweenSorted(fromHexId, hexId, map, transFx)) return AttackRangeMark::kVisible;
    return weaponIndirect ? AttackRangeMark::kIndirectBlind : AttackRangeMark::kNone;
}

}  // namespace cwg2
