// The rout flight 00497760 and its helpers (Stage 44, #45): the flee target (00497eb0, 00498650,
// 00498710, 00498810 under DEVIATION #225, 004748a0), the stop hex (00498000), the body's three
// exits and its call sites. Pins: re/export/stage44-evidence/pins-rout-{body,target}.md.
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "combat_test_util.h"
#include "gamedata/map.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules/org_chart.h"
#include "rules/retreat.h"
#include "rules/rout_flight.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

constexpr int kInfantry = 0;  // makeUnitTypes() idx 0: class 1, Stack 1

// A uniform Grass board (20x20 by default) with hand-built reach tables.
struct FleeBoard {
    SpreadTable types = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map;
    TileInfoTable tiles = makeUniformTileInfo();
    TerrFxTable terrain = makeUniformTerrFx();
    TransFxTable trans = makeUniformTransFx();
    BattleState state;
    explicit FleeBoard(int cols = 20, int rows = 20) : map(makeUniformMap(cols, rows)) {}
    RuleTables tables() const { return {types, weapons, map, tiles, terrain, trans}; }

    int add(int hexId, int side, int men = 100) {
        BattleUnit u;
        u.rosterIndex = int(state.units.size());
        u.side = side;
        u.hexId = hexId;
        u.unitTypeIdx = kInfantry;
        u.formation = 1;
        u.men = u.origMen = men;
        u.supply = 6;
        return state.addUnit(u);
    }
    void supplyHex(int hexId, int side) {
        MapHex& h = hexRef(map, hexId);
        h.list18 = {0, 0};
        h.list18[size_t(side)] = 1;
    }
};

// Every hex unreachable except those given.
FleeReach reachOf(std::initializer_list<std::pair<int, int>> costs) {
    FleeReach r;
    r.cost.assign(10000, kBlockedMoveCost);
    r.pred.assign(10000, -1);
    for (const auto& [hex, cost] : costs) r.cost[size_t(hex)] = cost;
    return r;
}

}  // namespace

TEST_CASE("00497eb0: only a mode-2 unit at or next to its target has reached it") {
    const ScenarioMap map = makeUniformMap(20, 20);
    BattleUnit u;
    u.fleeTargetHexId = 1010;
    for (const int mode : {0, 1}) {
        u.fleeMode = mode;
        CHECK_FALSE(fleeTargetReached(u, 1010, map));  // 497ece..497edc
    }
    u.fleeMode = 2;
    CHECK(fleeTargetReached(u, 1010, map));   // the hex itself
    CHECK(fleeTargetReached(u, 1009, map));   // N of 1010 is 1009, so 1010 is S of 1009
    CHECK(fleeTargetReached(u, 1110, map));   // even column 10: (+1, 0) is a neighbour
    CHECK_FALSE(fleeTargetReached(u, 1012, map));  // two rows away
    u.fleeTargetHexId = kNoFleeTarget;
    CHECK_FALSE(fleeTargetReached(u, 1010, map));
}

TEST_CASE("004748a0: a -1 partner is adjacent to any hex on the original map's edge") {
    const ScenarioMap map = makeUniformMap(20, 20);
    CHECK(adjacentOnOriginalMap(1010, 1011, map));
    CHECK_FALSE(adjacentOnOriginalMap(1010, 1012, map));
    CHECK_FALSE(adjacentOnOriginalMap(1010, -1, map));  // every neighbour on the map
    CHECK(adjacentOnOriginalMap(0, -1, map));           // (0, -1) is off the map: 004747e0 gives -1
    CHECK(adjacentOnOriginalMap(1018, -1, map));        // row 18 = H-2: its S neighbour (row 19) is off
    // An odd column's row 0 is off the original map, so 0000's neighbour 0100 never matches.
    CHECK_FALSE(adjacentOnOriginalMap(0, 100, map));
}

TEST_CASE("00498650: a reachable hex on the original map next to the partner") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    addCommandingHq(b.state, u, 1505, /*formation=*/1);
    const BattleUnit* hq = commandingHqUnit(b.state, b.state.units[size_t(u)]);
    REQUIRE(hq);
    const auto map = b.map;
    CHECK_FALSE(hqNeighbourReachable(b.state, nullptr, reachOf({{1504, 3}}), map));  // 0044acf0's 99999
    CHECK_FALSE(hqNeighbourReachable(b.state, hq, reachOf({{1505, 0}}), map));  // the partner's own hex
    CHECK(hqNeighbourReachable(b.state, hq, reachOf({{1504, 3}}), map));
    CHECK_FALSE(hqNeighbourReachable(b.state, hq, reachOf({{1503, 3}}), map));  // two away
}

TEST_CASE("00498710: the cheapest admitting hex next to the partner, ties in direction order") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    addCommandingHq(b.state, u, 1505, 1);
    const auto hqOf = [&]() -> const BattleUnit& { return *commandingHqUnit(b.state, b.state.units[size_t(u)]); };
    // Column 15 is odd: N 1504, (+1,-1) 1604, (+1,0) 1605, S 1506, (-1,0) 1405, (-1,-1) 1404.
    CHECK(hqLegEnd(b.state, hqOf(), u, reachOf({{1504, 9}, {1605, 4}, {1506, 4}}), b.tables()) == 1605);
    CHECK(hqLegEnd(b.state, hqOf(), u, reachOf({{1504, 4}, {1605, 4}}), b.tables()) == 1504);  // strict <
    // An enemy on the cheapest refuses it (004dca30 4dcb05).
    b.add(1605, 1);
    CHECK(hqLegEnd(b.state, hqOf(), u, reachOf({{1504, 9}, {1605, 4}}), b.tables()) == 1504);
    CHECK(hqLegEnd(b.state, hqOf(), u, reachOf({}), b.tables()) == kNoFleeTarget);  // none reachable
}

TEST_CASE("Ruling 5: a partner trapped earlier in the attack sends the HQ leg to hex 0000") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    addCommandingHq(b.state, u, 1505, 1);
    const int hqIdx = int(b.state.units.size()) - 1;
    b.state.removalsPendingThisAttack.push_back(hqIdx);  // 004974c0: its +0x8c reads -1
    const BattleUnit& hq = b.state.units[size_t(hqIdx)];
    REQUIRE(b.state.recordHexId(hq) == -1);
    // (0, -1)'s only neighbour on the original map is (0, 0), d3.
    CHECK(hqNeighbourReachable(b.state, &hq, reachOf({{0, 30}}), b.map));
    CHECK_FALSE(hqNeighbourReachable(b.state, &hq, reachOf({{1504, 3}}), b.map));  // its live hex is not read
    CHECK(hqLegEnd(b.state, hq, u, reachOf({{0, 30}, {1504, 3}}), b.tables()) == 0);
}

TEST_CASE("DEVIATION #225: 00498810 takes the cheapest reachable supply hex of the unit's side") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    // Scan order: column 3 first, then 6, then 8 (col outer, row inner).
    b.supplyHex(305, 0);
    b.supplyHex(605, 0);
    b.supplyHex(805, 0);
    b.supplyHex(1205, 1);  // the other side's: never a candidate
    // Q1's first example: A 50, B 60, C 20. The original's latch scores C as B and keeps A.
    CHECK(supplyFleeTarget(b.state, u, reachOf({{305, 50}, {605, 60}, {805, 20}, {1205, 1}}), b.tables()) == 805);
    // Q1's second: A open but cut off. The original's latch leaves no target.
    CHECK(supplyFleeTarget(b.state, u, reachOf({{605, 60}, {805, 20}}), b.tables()) == 805);
    // Ties keep the scan's first.
    CHECK(supplyFleeTarget(b.state, u, reachOf({{305, 20}, {605, 20}, {805, 20}}), b.tables()) == 305);
    CHECK(supplyFleeTarget(b.state, u, reachOf({{1205, 1}}), b.tables()) == kNoFleeTarget);
}

TEST_CASE("00498810: a refused supply hex is scored at its first admitting neighbour") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    b.supplyHex(605, 0);
    b.add(605, 1);  // an enemy holds the supply hex: 004dca30(..., 0) refuses it
    // Column 6 is even: N 604 first. 604 admits, so it stands in, even though 705 is cheaper.
    CHECK(supplyFleeTarget(b.state, u, reachOf({{604, 9}, {705, 2}, {605, 1}}), b.tables()) == 604);
    // An enemy on 604 too: the next neighbour in direction order, (+1, 0) 705.
    b.add(604, 1);
    CHECK(supplyFleeTarget(b.state, u, reachOf({{604, 9}, {705, 2}, {605, 1}}), b.tables()) == 705);
}

TEST_CASE("00498000: the walk spends the MP with no 1 -> 0 collapse, then steps back to an admitting hex") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    const std::vector<int> path{1010, 1011, 1012, 1013, 1014, 1015, 1016};
    // TARGET's worked example: MP 9, costs 2, 2, 2, 2, 1 -> hex 5 (the executor's 1 -> 0 stops on hex 4).
    const std::vector<int> costs{2, 2, 2, 2, 1, 5};
    const PathStepCost byStep = [&](int from, int, int) { return costs[size_t(from - 1010)]; };
    CHECK(stopHexAlongPath(b.state, u, path, 9, byStep, true, b.tables()) == 1015);
    // MP 8: the fifth step leaves -1, so hex 4.
    CHECK(stopHexAlongPath(b.state, u, path, 8, byStep, true, b.tables()) == 1014);
    // A cost of 0 stops before the step (c < 1).
    const PathStepCost zeroThird = [&](int from, int, int) { return from == 1012 ? 0 : 1; };
    CHECK(stopHexAlongPath(b.state, u, path, 9, zeroThird, true, b.tables()) == 1012);
    // The ZOC test reads the live MP: the step cost sees 9, 7, 5, ...
    std::vector<int> seen;
    const PathStepCost record = [&](int, int, int mp) { seen.push_back(mp); return 2; };
    stopHexAlongPath(b.state, u, path, 9, record, true, b.tables());
    CHECK(seen == std::vector<int>{9, 7, 5, 3, 1});
    // No step affordable: the unit's own hex.
    const PathStepCost dear = [](int, int, int) { return 50; };
    CHECK(stopHexAlongPath(b.state, u, path, 9, dear, true, b.tables()) == 1010);
    CHECK(stopHexAlongPath(b.state, u, std::vector<int>{1010}, 9, dear, true, b.tables()) == 1010);
    CHECK(stopHexAlongPath(b.state, u, std::vector<int>{}, 9, dear, true, b.tables()) == 1010);
}

TEST_CASE("00498000: the walk-back skips refused hexes and ends on the unit's own hex") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    const std::vector<int> path{1010, 1011, 1012, 1013};
    const PathStepCost one = [](int, int, int) { return 1; };
    // Two friends on 1013 (occupancy 2) and an enemy on 1012: back to 1011.
    b.add(1013, 0);
    b.add(1013, 0);
    b.add(1012, 1);
    CHECK(stopHexAlongPath(b.state, u, path, 9, one, true, b.tables()) == 1011);
    b.add(1011, 1);
    CHECK(stopHexAlongPath(b.state, u, path, 9, one, true, b.tables()) == 1010);
}

TEST_CASE("00497760 C-F: entry mode 0 heads for the HQ partner when a hex next to it is reachable") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    addCommandingHq(b.state, u, 1505, 1);
    b.supplyHex(305, 0);
    const FleeReach reach = reachOf({{1010, 0}, {1504, 6}, {1605, 5}, {305, 3}});
    const FleeDecision d = decideFleeTarget(b.state, u, reach, b.tables());
    const BattleUnit& unit = b.state.units[size_t(u)];
    CHECK(unit.fleeMode == 1);
    CHECK(unit.fleeTargetHexId == kNoFleeTarget);  // mode 1 never stores its target (497aa4)
    CHECK(d.hqReachable);
    CHECK(d.pathTarget == 1605);
}

TEST_CASE("00497760 C-F: no partner, or none reachable, gives mode 2 and the cheapest supply hex") {
    for (const bool withHq : {false, true}) {
        INFO("partner " << withHq);
        FleeBoard b;
        const int u = b.add(1010, 0);
        if (withHq) addCommandingHq(b.state, u, 1505, 1);
        b.supplyHex(305, 0);
        b.supplyHex(1705, 0);
        const FleeDecision d = decideFleeTarget(b.state, u, reachOf({{305, 8}, {1705, 4}}), b.tables());
        CHECK(b.state.units[size_t(u)].fleeMode == 2);
        CHECK(b.state.units[size_t(u)].fleeTargetHexId == 1705);
        CHECK(d.pathTarget == 1705);
        CHECK_FALSE(d.hqReachable);
    }
}

TEST_CASE("00497760 E: a mode-1 unit with no path to the HQ leg drops to mode 2 with a fresh target") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    b.supplyHex(305, 0);
    b.state.units[size_t(u)].fleeMode = 1;  // persisted, and its partner has gone
    const FleeDecision d = decideFleeTarget(b.state, u, reachOf({{305, 8}}), b.tables());
    CHECK(b.state.units[size_t(u)].fleeMode == 2);
    CHECK(d.pathTarget == 305);
    // A reachable partner whose neighbours all refuse the unit (00498710 -> 99999): mode 2 too.
    FleeBoard c;
    const int v = c.add(1010, 0);
    addCommandingHq(c.state, v, 1505, 1);
    c.supplyHex(305, 0);
    for (const int n : {1504, 1604, 1605, 1506, 1405, 1404}) c.add(n, 1);
    c.state.units[size_t(v)].fleeMode = 1;
    const FleeDecision e = decideFleeTarget(c.state, v, reachOf({{1504, 6}, {305, 8}}), c.tables());
    CHECK(e.hqReachable);
    CHECK(c.state.units[size_t(v)].fleeMode == 2);
    CHECK(e.pathTarget == 305);
}

TEST_CASE("00497760 C: a mode-2 target sticks until it is unreachable, the unit's hex is not its side's, or none") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    b.supplyHex(305, 0);
    b.supplyHex(1705, 0);
    BattleUnit& unit = b.state.units[size_t(u)];
    unit.fleeMode = 2;
    unit.fleeTargetHexId = 305;
    b.state.vpOwner[1010] = 0;
    const FleeReach reach = reachOf({{305, 8}, {1705, 4}});
    CHECK(decideFleeTarget(b.state, u, reach, b.tables()).pathTarget == 305);  // the cheaper 1705 is ignored
    CHECK(unit.fleeTargetHexId == 305);
    b.state.vpOwner[1010] = 1;  // the enemy owns the unit's hex
    CHECK(decideFleeTarget(b.state, u, reach, b.tables()).pathTarget == 1705);
    unit.fleeTargetHexId = 305;
    b.state.vpOwner.erase(1010);  // unowned (2) is not the unit's side either
    CHECK(decideFleeTarget(b.state, u, reach, b.tables()).pathTarget == 1705);
    unit.fleeTargetHexId = 305;
    b.state.vpOwner[1010] = 0;
    CHECK(decideFleeTarget(b.state, u, reachOf({{1705, 4}}), b.tables()).pathTarget == 1705);  // unreachable
    unit.fleeTargetHexId = kNoFleeTarget;
    CHECK(decideFleeTarget(b.state, u, reach, b.tables()).pathTarget == 1705);
}

TEST_CASE("00497760 F: a target on the unit's own hex is a path; no reachable supply hex is none") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    b.supplyHex(1010, 0);
    b.state.vpOwner[1010] = 0;
    CHECK(decideFleeTarget(b.state, u, reachOf({{1010, 0}}), b.tables()).pathTarget == 1010);
    FleeBoard c;
    const int v = c.add(1010, 0);
    c.supplyHex(305, 0);
    const FleeDecision d = decideFleeTarget(c.state, v, reachOf({{1010, 0}}), c.tables());
    CHECK(d.pathTarget == kNoFleeTarget);
    CHECK(c.state.units[size_t(v)].fleeMode == 2);
    CHECK(c.state.units[size_t(v)].fleeTargetHexId == kNoFleeTarget);
}
