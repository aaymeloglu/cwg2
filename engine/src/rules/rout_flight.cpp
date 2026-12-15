#include "rules/rout_flight.h"

#include <algorithm>
#include <cstddef>

#include "gamedata/map.h"
#include "rules/combat.h"         // captureSupply, captureWeaponCost (00494750)
#include "rules/combat_basics.h"  // roundHalfAway (00475250)
#include "rules/org_chart.h"      // commandingHqUnit (0044acf0)
#include "rules/movement.h"
#include "rules/presentation.h"   // the notices' string ids (pins-rout-body.md §5)
#include "rules/retreat.h"        // admitsAt (004dca30), removeFromField

// The rout flight, 00497760, and its helpers. Declarations and the pins are in rout_flight.h.
namespace cwg2 {
namespace {

// 004747e0(hex, d): the neighbour's id, or -1 when it is off the original map.
int originalNeighbour(int hexId, int d, const ScenarioMap& map) {
    const auto [col, row] = hexColRow(hexId);
    const auto [nc, nr] = hexNeighbors(col, row)[size_t(d)];
    return originalHexOnMap(map, nc, nr) ? hexIdOf(nc, nr) : -1;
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

// 00498000(unit, path, n, 1): c = Flee, else Attack when Flee is 0 (4980fa..49810d).
int fleeStopHex(const BattleState& state, int unitIdx, std::span<const int> path, int mp, const RuleTables& t) {
    const PathStepCost cost = [&](int from, int to, int live) {
        const FleeStepCost e = fleeStepCost(state, unitIdx, from, to, live, t, FleeMode::kRoutFlight);
        return e.flee != 0 ? e.flee : e.attack;
    };
    return stopHexAlongPath(state, unitIdx, path, mp, cost, /*fleeFlag=*/true, t);
}

namespace {

constexpr int kDecisionFloodBudget = 1000;  // 0045d5d0(unit, 0, 1000, 0, 1) at 497865
// [0x4ea540], the double 0x3fe5559b3d07c84b (497cb5): 0.6667, not 2/3.
constexpr double kFlightMpFraction = 0.6667;

// 0045d650's buffer for a path that exists: the unit's hex, then each hex stepped into.
std::vector<int> fleeBuffer(const FleeReach& reach, int fromHexId, int toHexId) {
    std::vector<int> buffer{fromHexId};
    const std::vector<int> steps = fleePath(reach, fromHexId, toHexId);
    buffer.insert(buffer.end(), steps.begin(), steps.end());
    return buffer;
}

// 00498000(..., 0) at 4976f2 and 47750f. The flood charged each predecessor
// edge at the same live MP. Its terminal enemy step uses Attack (possibly
// with a formation cost), but 004dca30 never admits that endpoint.
std::optional<std::vector<int>> ordinaryMovePath(const BattleState& state, int unitIdx, int target,
                                                 const FleeReach& reach, const RuleTables& t) {
    if (!pathExists(reach, target)) return std::nullopt;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const auto path = fleeBuffer(reach, unit.hexId, target);
    const PathStepCost cost = [&](int from, int to, int) { return reach.costAt(to) - reach.costAt(from); };
    const int stop = stopHexAlongPath(state, unitIdx, path, unit.mp, cost, /*fleeFlag=*/false, t);
    if (stop == kNoFleeTarget) return std::nullopt;
    if (stop == unit.hexId) return std::vector<int>{};

    // The ordinary 'M' uses the same cheapest prefix up to the stop, but the
    // executor collapses 1 MP to zero (45c665). In that case the last step,
    // necessarily a one-point step, never runs. Submit only the walked prefix.
    const auto last = std::find(path.begin(), path.end(), stop);
    if (last == path.end()) return std::nullopt;
    const bool shortStep = last != path.begin() + 1 && reach.costAt(*(last - 1)) == unit.mp - 1;
    return std::vector<int>(path.begin() + 1, shortStep ? last : last + 1);
}

}  // namespace

std::vector<int> withdrawalMovePath(BattleState& state, int unitIdx, const RuleTables& t) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {};
    BattleUnit& unit = state.units[size_t(unitIdx)];
    if (!BattleState::occupiesBoard(unit) || isRouted(unit)) return {};
    const FleeReach reach = floodMoveDecisionRange(state, unitIdx, kDecisionFloodBudget, t);
    const BattleUnit* hq = commandingHqUnit(state, unit);
    // 49765b..497683 only initializes +0xe4. Unlike a rout, this never stores
    // the supply target (+0xe8) or retries a failed HQ leg in supply mode.
    if (unit.fleeMode == 0) unit.fleeMode = hqNeighbourReachable(state, hq, reach, t.map) ? 1 : 2;
    if (unit.fleeMode == 1 && !hq) return {};
    const int target = unit.fleeMode == 1 ? hqLegEnd(state, *hq, unitIdx, reach, t)
                                          : supplyFleeTarget(state, unitIdx, reach, t);
    return ordinaryMovePath(state, unitIdx, target, reach, t).value_or(std::vector<int>{});
}

std::optional<std::vector<int>> aiMovePath(const BattleState& state, int unitIdx, int target,
                                           const RuleTables& t) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size() || !hexAt(t.map, target)) return std::nullopt;
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int budget = 10 * hexDistance(unit.hexId, target); // 4774b6..4774cb
    const FleeReach reach = floodMoveDecisionRange(state, unitIdx, budget, t, target);
    return ordinaryMovePath(state, unitIdx, target, reach, t);
}

RoutFlightResult executeRoutFlight(BattleState& state, int unitIdx, std::optional<FleeAttackHexes> attack,
                                   const RuleTables& t, const StatRollInputs& rolls) {
    RoutFlightResult out;
    BattleUnit& unit = state.units[size_t(unitIdx)];  // nothing below adds a unit
    const int side = unit.side;
    out.record = {unitIdx, RoutExit::kFled, unit.hexId, kNoFleeTarget, unit.hexId, {}};

    // A -> B, the early delete (4977c9..497855): notice 255 (gated 4977c9..4977e4), the lift (497802),
    // +0xac 5 (49781b), 00494750(unit, 0, 0, 3, mode) (497829: Weapon Cost x trunc(men/8) on the men
    // intact, no supply), then 0046c670 (497832). No tally. 00449cb0 (UI selection) is the shell's.
    if (fleeTargetReached(unit, unit.hexId, t.map)) {
        if (!attack || side == state.viewerSide()) out.notices.push_back({kRoutEarlyDeleteId, kNoticeTitleId, 3, side});
        out.record.exit = RoutExit::kEarlyDelete;
        out.menBeforeRemoval = unit.men;
        captureWeaponCost(state, unitIdx, unit.men, WeaponCapture::kEighthMen, t.weapons);
        removeFromField(state, unitIdx);
        // DEVIATION (#224, original defect, not ported): inside an attack 0046c670 deletes the record at
        // once and shifts the roster under the wrappers' slot arrays and 0044d2b0's attacker index. The
        // port leaves the removal for the attack's tail with its other removals; at half start it is
        // immediate, as in the original.
        if (attack) state.removalsPendingThisAttack.push_back(unitIdx);
        return out;
    }

    const FleeReach reach = floodFleeRange(state, unitIdx, kDecisionFloodBudget, t, attack, FleeMode::kRoutFlight);  // 497865
    const FleeDecision decision = decideFleeTarget(state, unitIdx, reach, t);       // C..F

    // The no-path removal (497b45..497c91), half start only (497b38): inside an attack a unit with no
    // path takes the flight. 004b7ec0 and the dead clip block are presentation.
    if (decision.pathTarget == kNoFleeTarget && !attack) {
        if (side == state.viewerSide()) out.notices.push_back({kRoutNoPathId, kNoticeTitleId, 2, side});
        const int supply = unit.supply;  // 497bc3 / 497bc5
        unit.supply = 0;
        // Men Deserted (497c03, 0x7d0f90): g_AttackInProgress is clear here (497b38), so 497bcd always
        // skips the Men Surrendered add (497be8).
        // DEVIATION (#226, original defect, not ported): 497c03 adds roster record `side`'s men
        // (unit[side].+0xbc); the port adds this unit's.
        state.losses.deserted[size_t(side)] += unit.men;
        // 497c21, behind [0x4f9ef8] == 0. Port bound: [0x4f9ef8] is the last 0048e740's stale friendly-fire
        // flag, taken as 0 at half start. 00494750(unit, supply, 1, 2, mode): the supply, and Weapon Cost x
        // trunc(men/2), on the men before the zero.
        out.supplyCaptured = captureSupply(state, unitIdx, supply, t.weapons);
        captureWeaponCost(state, unitIdx, unit.men, WeaponCapture::kHalfMen, t.weapons);
        removeFromField(state, unitIdx);  // 497c6d, 497c7a; 00497f60 deletes it (497fd5)
        out.record.exit = RoutExit::kNoPathRemoval;
        return out;
    }

    // The flight (497c92..497ea6). The MP store follows the decision flood, whose ZOC operand read the
    // earlier MP (497caf..497cc4; 00475250 rounds half away). The clip (00403650, action 3) and the
    // camera (004b7660) are presentation.
    unit.mp = roundHalfAway(double(unitFullMp(unit, t.unitTypes)) * kFlightMpFraction);
    // With no path the buffer is empty: n stays 0 (zeroed at 497766; a failed 0045d650 writes 0 or
    // nothing), so 00498000 returns the unit's own hex and the unit does not move.
    const std::vector<int> path = decision.pathTarget == kNoFleeTarget
                                      ? std::vector<int>{}
                                      : fleeBuffer(reach, unit.hexId, decision.pathTarget);
    const int stop = fleeStopHex(state, unitIdx, path, unit.mp, t);  // 497cf6
    out.record.stopHexId = stop;
    // 497d00..497d3d: the selection globals ([0x5e1730] or [0x5f4d60] = unit), then 004b7660(-1, unit), the
    // camera: 4b77ba 0049de60 -> 00478950 -> 0049afd0 -> 0047a5c0 -> 0049d120 / 0049c5e0, whose draw-time
    // store (49d31b / 49c6e3, #103) refreshes this unit's stat9 before the walk. It is the only refresh when
    // the walk does not run. Port bound: 004b7660's gate (4b7672) takes Auto-Select Next Unit ([0x5f3e05],
    // #165) at its default 1, and the fog test (4b76f6..4b772c) as passing.
    refreshUnitMorale(state, unitIdx, t);
    // 497d68: 0045c1e0(unit, stop, 0, 1, 0) re-floods from the flight MP and walks its own path to the stop.
    if (stop != kNoFleeTarget && stop != unit.hexId)
        walkFleePath(state, unitIdx, stop, t, attack, FleeMode::kRoutFlight, &out.record.hexes, rolls);  // 497d68
    unit.attackedFromDir = {};  // 004946c0 (497d71)
    if (attack) {
        // 497d98..497dad: the whole supply to the enemy, not gated on [0x4f9ef8].
        const int supply = unit.supply;
        unit.supply = 0;
        out.supplyCaptured = captureSupply(state, unitIdx, supply, t.weapons);
    }
    // 497dc6..497e1d: a mode-1 unit drops to mode 2 with no target unless its partner still exists, is
    // not next to it (004748a0 on the partner's record hex) and a hex next to it was reachable.
    if (unit.fleeMode == 1) {
        unit.fleeMode = 2;
        unit.fleeTargetHexId = kNoFleeTarget;
        if (decision.hq && !adjacentOnOriginalMap(unit.hexId, state.recordHexId(*decision.hq), t.map) &&
            decision.hqReachable)
            unit.fleeMode = 1;
    }
    // 497e58..497e8f: notice 257, ungated; audience 3 for the current player's unit, else 2.
    if (fleeTargetReached(unit, unit.hexId, t.map))
        out.notices.push_back({kRoutFledId, kWarningTitleId, side == state.currentSide ? 3 : 2, side});
    out.record.toHexId = unit.hexId;
    return out;
}

}  // namespace cwg2
