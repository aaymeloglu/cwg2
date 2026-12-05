#include "rules/rout_flight.h"

#include <cstddef>

#include "gamedata/map.h"
#include "rules/indirect_fire.h"  // originalHexOnMap (00475620)
#include "rules/org_chart.h"      // commandingHqUnit (0044acf0)
#include "rules/retreat.h"        // admitsUnit (004dca30)

// The rout flight, 00497760, and its helpers. Declarations and the pins are in rout_flight.h.
namespace cwg2 {
namespace {

// 004747e0(hex, d): the neighbour's id, or -1 when it is off the original map.
int originalNeighbour(int hexId, int d, const ScenarioMap& map) {
    const auto [col, row] = hexColRow(hexId);
    const auto [nc, nr] = hexNeighbors(col, row)[size_t(d)];
    return originalHexOnMap(map, nc, nr) ? hexIdOf(nc, nr) : -1;
}

// 004dca30(col, row, unit, flag) for a board unit.
bool admitsAt(const BattleState& state, int unitIdx, int col, int row, const RuleTables& t, bool fleeFlag) {
    return admitsUnit(state, state.units[size_t(unitIdx)], unitIdx, col, row, t, fleeFlag);
}

}  // namespace

// 00497eb0 (bytes 497eb0..497f58): 497ece..497edc mode 0 or 1 -> 0; 497ee8..497efd the hex itself;
// 497f0c..497f36 the six 00474650 neighbours, -1 off the grid (0..W-1, 0..H-1), not 00475620.
bool fleeTargetReached(const BattleUnit& unit, int hexId, const ScenarioMap& map) {
    if (unit.fleeMode == 0 || unit.fleeMode == 1) return false;
    if (unit.fleeTargetHexId == hexId) return true;
    const auto [col, row] = hexColRow(hexId);
    for (const auto& [nc, nr] : hexNeighbors(col, row))
        if (inMapBounds(map, nc, nr) && unit.fleeTargetHexId == hexIdOf(nc, nr)) return true;
    return false;
}

// 004748a0 (decomp): 1 when 004747e0(a, d) == b for some d.
bool adjacentOnOriginalMap(int aHexId, int bHexId, const ScenarioMap& map) {
    for (int d = 0; d < 6; ++d)
        if (originalNeighbour(aHexId, d, map) == bHexId) return true;
    return false;
}

// 00498650 (bytes 498650..49870a): an hq outside 0..g_NumUnits-1 -> 0; split hq +0x8c (00475530: -1 ->
// (0, -1)); for d 0..5, a neighbour with 00475620 and reach != 99999 -> 1.
bool hqNeighbourReachable(const BattleState& state, const BattleUnit* hq, const FleeReach& reach,
                          const ScenarioMap& map) {
    if (!hq) return false;
    const int hqHex = state.recordHexId(*hq);
    for (int d = 0; d < 6; ++d) {
        const int n = originalNeighbour(hqHex, d, map);
        if (n >= 0 && reach.costAt(n) != kBlockedMoveCost) return true;
    }
    return false;
}

// 00498710 (bytes 498710..49880a): best and result start at 99999 (498716..49871c); a neighbour wins
// with 00475620 (49879e), 004dca30(c, r, unit, 0) (4987c7) and reach < best (4987ed jle: ties keep
// the first).
int hqLegEnd(const BattleState& state, const BattleUnit& hq, int unitIdx, const FleeReach& reach,
             const RuleTables& t) {
    int best = kBlockedMoveCost;
    int result = kNoFleeTarget;
    const auto [col, row] = hexColRow(state.recordHexId(hq));
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {
        if (!originalHexOnMap(t.map, nc, nr) || !admitsAt(state, unitIdx, nc, nr, t, /*fleeFlag=*/false)) continue;
        const int cost = reach.costAt(hexIdOf(nc, nr));
        if (cost < best) {
            best = cost;
            result = hexIdOf(nc, nr);
        }
    }
    return result;
}

// 00498810 (bytes 498810..498982): col 0..W-1 outer, row 0..H-1 inner; a cell with 00475620 and
// +0x98[side] != 0 is a candidate. When 004dca30(c, r, unit, 0) refuses it, its neighbours d 0..5
// are tried with 004dca30(..., 0) and the first that admits stands in for it (none: the supply hex
// itself). A candidate wins only with reach < best (best starts 99999), so an unreachable one never
// wins, and the result is 99999 when none does.
// DEVIATION (#225, original defect, not ported): the original's candidate cell (nx, ny) starts at -1
// and is reset to -1 only when a candidate wins (49893d, 498945); a directly admitted supply hex is
// used only while nx == -1 (4988fb..498906), so after a loser every later admitted supply hex is
// skipped and the loser scored again in its place. An admitted but unreachable first supply hex
// then leaves no target, and a half-start flight becomes the no-path surrender. The port scores
// each supply hex (or its stand-in) on its own: the strictly cheapest wins, ties keep the scan's
// first.
int supplyFleeTarget(const BattleState& state, int unitIdx, const FleeReach& reach, const RuleTables& t) {
    const int side = state.units[size_t(unitIdx)].side;
    int best = kBlockedMoveCost;
    int result = kNoFleeTarget;
    for (int col = 0; col < t.map.info.xsize; ++col) {
        for (int row = 0; row < t.map.info.ysize; ++row) {
            if (!originalHexOnMap(t.map, col, row)) continue;
            const MapHex* hex = hexAt(t.map, hexIdOf(col, row));
            if (!hex || !isSupplyHex(*hex, side)) continue;
            int candidate = hexIdOf(col, row);
            if (!admitsAt(state, unitIdx, col, row, t, /*fleeFlag=*/false)) {
                for (const auto& [nc, nr] : hexNeighbors(col, row)) {
                    if (admitsAt(state, unitIdx, nc, nr, t, /*fleeFlag=*/false)) {
                        candidate = hexIdOf(nc, nr);
                        break;
                    }
                }
            }
            const int cost = reach.costAt(candidate);
            if (cost < best) {
                best = cost;
                result = candidate;
            }
        }
    }
    return result;
}

namespace {

// 0045d650's test (45d650..): no path to 99999 or to a hex whose reach is 99999 or more.
bool pathExists(const FleeReach& reach, int target) {
    return target != kNoFleeTarget && reach.costAt(target) < kBlockedMoveCost;
}

}  // namespace

FleeDecision decideFleeTarget(BattleState& state, int unitIdx, const FleeReach& reach, const RuleTables& t) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    FleeDecision out;
    out.hq = commandingHqUnit(state, unit);                            // 49787a
    out.hqReachable = hqNeighbourReachable(state, out.hq, reach, t.map);  // 497887
    const auto repick = [&] { unit.fleeTargetHexId = supplyFleeTarget(state, unitIdx, reach, t); };
    // C: the reach read is [0x529350] at the target, (0, 0) for 99999 (4978a3..4978e2); the owner test
    // reads the unit's own hex, not the target's (bytes; whether that is intended is not settled).
    if (unit.fleeMode == 2 &&
        (reach.costAt(unit.fleeTargetHexId == kNoFleeTarget ? 0 : unit.fleeTargetHexId) == kBlockedMoveCost ||
         state.ownerAt(unit.hexId) != unit.side || unit.fleeTargetHexId == kNoFleeTarget))
        repick();
    if (unit.fleeMode == 0) {  // D: 497a1b jne skips the whole block
        if (out.hq && out.hqReachable) unit.fleeMode = 1;
        if (unit.fleeMode != 1) {
            unit.fleeMode = 2;
            repick();
        }
    }
    if (unit.fleeMode == 1) {  // E
        if (out.hqReachable) {
            const int legEnd = hqLegEnd(state, *out.hq, unitIdx, reach, t);
            if (pathExists(reach, legEnd)) out.pathTarget = legEnd;
        }
        if (out.pathTarget == kNoFleeTarget) {
            unit.fleeMode = 2;
            repick();
        }
    }
    if (out.pathTarget == kNoFleeTarget && pathExists(reach, unit.fleeTargetHexId))  // F
        out.pathTarget = unit.fleeTargetHexId;
    return out;
}

// 00498000 (bytes 498000..49821e; decomp).
int stopHexAlongPath(const BattleState& state, int unitIdx, std::span<const int> path, int mp,
                     const PathStepCost& stepCost, bool fleeFlag, const RuleTables& t) {
    const int ownHex = state.units[size_t(unitIdx)].hexId;
    const int n = int(path.size());
    if (n == 1) return path[0];
    if (n == 0) return ownHex;
    // 49807e..498140: the live MP (+0xa0) is debited as the walk goes, so each step's ZOC test reads
    // it; restored at 498156. No 1 -> 0 collapse.
    int stop = kNoFleeTarget;
    int live = mp;
    for (int i = 0; i + 1 < n; ++i) {
        const int cost = stepCost(path[size_t(i)], path[size_t(i) + 1], live);
        live -= cost;
        if (live < 0 || cost < 1) break;
        stop = path[size_t(i) + 1];
    }
    if (stop == kNoFleeTarget) return ownHex;
    // 49818e..498206: step back until 004dca30(stop, unit, flee) admits, the tries reach n, or the
    // walk is back on the unit's hex.
    for (int tries = 0;;) {
        const auto [col, row] = hexColRow(stop);
        if (admitsAt(state, unitIdx, col, row, t, fleeFlag) || tries >= n) return stop;
        ++tries;
        if (ownHex == stop) return stop;
        int j = 0;
        while (j < n && path[size_t(j)] != stop) ++j;
        if (j == n) return kNoFleeTarget;
        stop = j > 0 ? path[size_t(j) - 1] : path[0];
    }
}

}  // namespace cwg2
