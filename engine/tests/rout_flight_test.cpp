// The rout flight 00497760 and its helpers (Stage 44, #45): the flee target (00497eb0, 00498650,
// 00498710, 00498810 under DEVIATION #225, 004748a0), the stop hex (00498000), the body's three
// exits and its call sites. Pins: re/export/stage44-evidence/pins-rout-{body,target}.md.
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "combat_test_util.h"
#include "gamedata/map.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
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

TEST_CASE("00497eb0: only a mode-2 unit at or next to its target has reached it", "[stage44]") {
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

TEST_CASE("004748a0: a -1 partner is adjacent to any hex on the original map's edge", "[stage44]") {
    const ScenarioMap map = makeUniformMap(20, 20);
    CHECK(adjacentOnOriginalMap(1010, 1011, map));
    CHECK_FALSE(adjacentOnOriginalMap(1010, 1012, map));
    CHECK_FALSE(adjacentOnOriginalMap(1010, -1, map));  // every neighbour on the map
    CHECK(adjacentOnOriginalMap(0, -1, map));           // (0, -1) is off the map: 004747e0 gives -1
    CHECK(adjacentOnOriginalMap(1018, -1, map));        // row 18 = H-2: its S neighbour (row 19) is off
    // An odd column's row 0 is off the original map, so 0000's neighbour 0100 never matches.
    CHECK_FALSE(adjacentOnOriginalMap(0, 100, map));
}

TEST_CASE("00498650: a reachable hex on the original map next to the partner", "[stage44]") {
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

TEST_CASE("00498710: the cheapest admitting hex next to the partner, ties in direction order", "[stage44]") {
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

TEST_CASE("Ruling 5: a partner trapped earlier in the attack sends the HQ leg to hex 0000", "[stage44]") {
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

TEST_CASE("DEVIATION #225: 00498810 takes the cheapest reachable supply hex of the unit's side", "[stage44]") {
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

TEST_CASE("00498810: a supply hex off 00475620's map is never scanned", "[stage44]") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    b.supplyHex(1019, 0);  // row 19 = H-1: off the original map, though the port's map holds it
    b.supplyHex(305, 0);
    CHECK(supplyFleeTarget(b.state, u, reachOf({{1019, 1}, {1018, 1}, {305, 50}}), b.tables()) == 305);
}

TEST_CASE("00498810: a refused supply hex is scored at its first admitting neighbour", "[stage44]") {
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

TEST_CASE("00498000: the walk spends the MP with no 1 -> 0 collapse, then steps back to an admitting hex", "[stage44]") {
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

TEST_CASE("00498000: the walk-back skips refused hexes and ends on the unit's own hex", "[stage44]") {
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

TEST_CASE("00497760 C-F: entry mode 0 heads for the HQ partner when a hex next to it is reachable", "[stage44]") {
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

TEST_CASE("00497760 C-F: no partner, or none reachable, gives mode 2 and the cheapest supply hex", "[stage44]") {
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

TEST_CASE("00497760 E: a mode-1 unit with no path to the HQ leg drops to mode 2 with a fresh target", "[stage44]") {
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

TEST_CASE("00497760 C: a mode-2 target sticks until it is unreachable, the unit's hex is not its side's, or none", "[stage44]") {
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

TEST_CASE("00497760 F: a target on the unit's own hex is a path; no reachable supply hex is none", "[stage44]") {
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

// ---- The body, 00497760 (pins-rout-body.md §1-§4) ----

namespace {

// makeWeapons() plus "Weapon Cost" 7 on 501: a removal's capture is then visible.
SpreadTable weaponsWithCost() {
    SpreadTable w = makeWeapons();
    w.header.push_back("Weapon Cost");
    for (auto& row : w.rows) row.push_back("7");
    return w;
}

// A FleeBoard whose units carry weapon 501 (Full Supply 8, Supply Cost 1, Weapon Cost 7) and are routed.
struct BodyBoard : FleeBoard {
    BodyBoard() { weapons = weaponsWithCost(); }
    int routed(int hexId, int side, int men = 400) {
        const int u = add(hexId, side, men);
        BattleUnit& unit = state.units[size_t(u)];
        unit.weaponIdx = 0;
        unit.outcomeCode = kOutcomeRouted;
        unit.formation = 0;
        unit.attackedFromDir.fill(true);
        return u;
    }
    BattleUnit& at(int u) { return state.units[size_t(u)]; }
    RoutFlightResult run(int u, std::optional<FleeAttackHexes> attack = std::nullopt) {
        return executeRoutFlight(state, u, attack, tables());
    }
};

// 00494750's supply arm on weapon 501: trunc(1 x men x count / 8).
int supplyCredit(int men, int count) { return men * count / 8; }

}  // namespace

TEST_CASE("00497760 flight at half start: 2/3 of full MP toward the cheapest supply hex, supply kept", "[stage44]") {
    BodyBoard b;
    const int u = b.routed(1010, 0);
    b.supplyHex(1015, 0);
    // Uniform Grass: Flee 3. Flight MP round(5 x 0.6667) = 3: one step per flight.
    const RoutFlightResult r = b.run(u);
    CHECK(r.record.exit == RoutExit::kFled);
    CHECK(b.at(u).fleeMode == 2);
    CHECK(b.at(u).fleeTargetHexId == 1015);
    CHECK(b.at(u).hexId == 1011);
    CHECK(r.record.toHexId == 1011);
    CHECK(r.record.hexes == std::vector<int>{1011});  // #260 #262: the stepped hexes, for presentation
    CHECK(b.at(u).mp == 0);
    CHECK(b.at(u).supply == 6);                                 // 497d79: only inside an attack
    CHECK(b.at(u).attackedFromDir == std::array<bool, 6>{});   // 004946c0 (497d71)
    CHECK(b.at(u).outcomeCode == kOutcomeRouted);
    CHECK(r.notices.empty());
    CHECK(b.state.losses.supplyCaptured == std::array<int, 2>{});
}

TEST_CASE("00497760 flight: ending at or next to the target raises notice 257, the current player's at audience 3", "[stage44]") {
    for (const int current : {0, 1}) {
        INFO("current side " << current);
        BodyBoard b;
        b.state.currentSide = current;
        const int u = b.routed(1012, 0);
        b.supplyHex(1015, 0);
        const RoutFlightResult r = b.run(u);
        REQUIRE(b.at(u).hexId == 1013);
        CHECK(r.notices.empty());  // 1013 is two from 1015
        const RoutFlightResult s = b.run(u);
        REQUIRE(b.at(u).hexId == 1014);
        REQUIRE(s.notices.size() == 1);
        CHECK(s.notices[0].bodyStringId == 257);
        CHECK(s.notices[0].titleStringId == 383);
        CHECK(s.notices[0].audience == (current == 0 ? 3 : 2));
        CHECK(s.notices[0].side == 0);
    }
}

TEST_CASE("00497760 early delete at half start: notice 255, off the field, Weapon Cost x men/8, no supply, no tally", "[stage44]") {
    BodyBoard b;
    const int u = b.routed(1014, 0, 400);
    b.supplyHex(1015, 0);
    b.at(u).fleeMode = 2;
    b.at(u).fleeTargetHexId = 1015;
    b.at(u).mp = 4;
    const RoutFlightResult r = b.run(u);
    CHECK(r.record.exit == RoutExit::kEarlyDelete);
    REQUIRE(r.notices.size() == 1);
    CHECK(r.notices[0].bodyStringId == 255);
    CHECK(r.notices[0].titleStringId == 382);
    CHECK(r.notices[0].audience == 3);
    CHECK(b.at(u).outcomeCode == kOutcomeRemoved);
    CHECK(b.at(u).men == 0);  // DEVIATION #191
    CHECK(b.state.unitsAt(1014).empty());
    CHECK(b.state.removalsPendingThisAttack.empty());  // immediate at half start
    CHECK(b.state.removedFromRoster(b.at(u)));
    CHECK(b.state.losses.weaponCostCaptured == std::array<int, 2>{0, 7 * (400 / 8)});
    CHECK(b.state.losses.supplyCaptured == std::array<int, 2>{});
    CHECK(b.state.losses.surrendered == std::array<int, 2>{});
    CHECK(b.state.losses.deserted == std::array<int, 2>{});
    CHECK(b.at(u).supply == 6);
    CHECK(b.at(u).mp == 4);  // the early delete stores no MP
}

TEST_CASE("00497760 early delete inside an attack: deferred to the attack's tail (DEVIATION #224), notice gated", "[stage44]") {
    BodyBoard b;
    const int other = b.routed(505, 0);
    const int u = b.routed(1014, 0, 400);
    const int after = b.routed(808, 0);
    b.supplyHex(1015, 0);
    b.at(u).fleeMode = 2;
    b.at(u).fleeTargetHexId = 1015;
    b.state.aiControlled = {true, false};  // [0x4ed15c] is the human's side, 1
    const FleeAttackHexes attack{1213, 1113};
    const RoutFlightResult r = b.run(u, attack);
    CHECK(r.record.exit == RoutExit::kEarlyDelete);
    CHECK(r.notices.empty());  // 4977c9..4977e4: in an attack, only for [0x4ed15c]'s side
    CHECK(r.menBeforeRemoval == 400);
    CHECK(b.state.removalsPendingThisAttack == std::vector<int>{u});
    CHECK(b.state.recordHexId(b.at(u)) == -1);
    CHECK_FALSE(b.state.removedFromRoster(b.at(u)));  // still a record until the tail
    // Every other unit keeps its identity and state.
    CHECK(b.at(other).hexId == 505);
    CHECK(b.at(after).hexId == 808);
    CHECK(b.at(after).outcomeCode == kOutcomeRouted);
    b.state.aiControlled = {false, true};
    b.at(after).fleeMode = 2;
    b.at(after).fleeTargetHexId = 808;
    CHECK(b.run(after, attack).notices.size() == 1);
}

TEST_CASE("00497760 no-path removal at half start: notice 167 for [0x4ed15c]'s side, supply and men/2 captured, "
          "its own men tallied as Men Deserted (497c03, #227; DEVIATION #226)", "[stage44]") {
    for (const int side : {0, 1}) {
        INFO("side " << side);
        BodyBoard b;
        b.routed(1505, 0, 100);  // roster records 0 and 1: the original's 497c03 would add one of these
        b.routed(1705, 1, 200);
        const int u = b.routed(1010, side, 400);  // no supply hex, no partner: no target
        b.at(u).supply = 5;
        const RoutFlightResult r = b.run(u);
        CHECK(r.record.exit == RoutExit::kNoPathRemoval);
        CHECK(b.at(u).fleeMode == 2);
        CHECK(b.at(u).fleeTargetHexId == kNoFleeTarget);
        // Hotseat: [0x4ed15c] is the current side, 0.
        CHECK(r.notices.size() == (side == 0 ? 1u : 0u));
        if (!r.notices.empty()) {
            CHECK(r.notices[0].bodyStringId == 167);
            CHECK(r.notices[0].titleStringId == 382);
            CHECK(r.notices[0].audience == 2);
        }
        std::array<int, 2> deserted{}, supply{}, cost{};
        deserted[size_t(side)] = 400;
        supply[size_t(1 - side)] = supplyCredit(400, 5);
        cost[size_t(1 - side)] = 7 * (400 / 2);
        CHECK(b.state.losses.deserted == deserted);
        CHECK(b.state.losses.surrendered == std::array<int, 2>{});  // 497be8 is dead
        CHECK(b.state.losses.supplyCaptured == supply);
        CHECK(r.supplyCaptured == supplyCredit(400, 5));
        CHECK(b.state.losses.weaponCostCaptured == cost);
        CHECK(b.at(u).supply == 0);
        CHECK(b.at(u).men == 0);
        CHECK(b.at(u).outcomeCode == kOutcomeRemoved);
        CHECK(b.state.unitsAt(1010).empty());
        CHECK(b.state.removalsPendingThisAttack.empty());
    }
}

TEST_CASE("00497760 with no path inside an attack takes the flight: no move, history cleared, all supply to the "
          "enemy, flight MP stored", "[stage44]") {
    BodyBoard b;
    const int u = b.routed(1010, 0, 400);
    b.at(u).supply = 5;
    b.at(u).mp = 0;
    b.at(u).stat9 = 1;  // stale
    // 004b7660's draw-time store (#103) refreshes stat9 before the walk, on the supply and history still held.
    BattleState expected = b.state;
    expected.units[size_t(u)].mp = 3;
    refreshUnitMorale(expected, u, b.tables());
    REQUIRE(expected.units[size_t(u)].stat9 != 1);
    const FleeAttackHexes attack{1213, 1113};
    const RoutFlightResult r = b.run(u, attack);
    CHECK(r.record.exit == RoutExit::kFled);
    CHECK(r.record.stopHexId == 1010);
    CHECK(r.record.hexes.empty());  // the executor did not run
    CHECK(b.at(u).hexId == 1010);
    CHECK(b.at(u).stat9 == expected.units[size_t(u)].stat9);
    CHECK(b.at(u).mp == 3);  // round(5 x 0.6667), and no move spent it
    CHECK(b.at(u).attackedFromDir == std::array<bool, 6>{});
    CHECK(b.at(u).supply == 0);
    CHECK(r.supplyCaptured == supplyCredit(400, 5));
    CHECK(b.state.losses.supplyCaptured == std::array<int, 2>{0, supplyCredit(400, 5)});
    CHECK(b.at(u).outcomeCode == kOutcomeRouted);
    CHECK(b.state.losses.surrendered == std::array<int, 2>{});
    CHECK(b.state.losses.deserted == std::array<int, 2>{});
}

TEST_CASE("00497760 tail: a mode-1 unit next to its partner after the flight drops to mode 2 with no target", "[stage44]") {
    BodyBoard b;
    const int u = b.routed(1010, 0);
    addCommandingHq(b.state, u, 1013, 1);
    b.supplyHex(305, 0);
    b.run(u);
    CHECK(b.at(u).hexId == 1011);
    CHECK(b.at(u).fleeMode == 1);  // not yet next to 1013
    b.run(u);
    CHECK(b.at(u).hexId == 1012);
    CHECK(b.at(u).fleeMode == 2);
    CHECK(b.at(u).fleeTargetHexId == kNoFleeTarget);
    // The next flight picks the supply hex (C: no target).
    b.run(u);
    CHECK(b.at(u).fleeTargetHexId == 305);
}

TEST_CASE("Ruling 5 through the body: a partner trapped earlier in the attack sends the flight toward hex 0000", "[stage44]") {
    // The partner's live (last) hex is `hqHex`; 004974c0 has made its record's -1.
    const auto flee = [](int hqHex) {
        BodyBoard b;
        const int u = b.routed(505, 0);
        addCommandingHq(b.state, u, hqHex, 1);
        const int hqIdx = int(b.state.units.size()) - 1;
        b.supplyHex(1515, 0);
        b.state.removalsPendingThisAttack.push_back(hqIdx);
        b.state.evictUnit(hqIdx);
        const FleeAttackHexes attack{1213, 1113};
        b.run(u, attack);
        return std::pair{b.at(u).hexId, b.at(u).fleeMode};
    };
    const auto [end, mode] = flee(1013);
    CHECK(mode == 1);  // interior: not "next to" hex -1
    CHECK(hexDistance(end, 0) == hexDistance(505, 0) - 1);
    // 497dd6 reads the record's -1, not the last hex: a partner last seen next to the end changes nothing.
    const auto [ec, er] = hexColRow(end);
    const auto [nc, nr] = hexNeighbors(ec, er)[0];
    REQUIRE(hexDistance(hexIdOf(nc, nr), end) == 1);
    CHECK(flee(hexIdOf(nc, nr)) == std::pair{end, 1});
}

TEST_CASE("00497760 per slot: a fled D0 leaves its retreat hex free for D1's 00498be0 (pins-rout-body.md §7)", "[stage44]") {
    BodyBoard b;
    for (auto& h : b.map.hexes) setHexTerrain(h, -1, b.tiles);  // unresolved terrain refuses everything
    for (int hex = 1009; hex <= 1016; ++hex) setHexTerrain(hexRef(b.map, hex), 1, b.tiles);
    b.supplyHex(1015, 0);
    b.add(1009, 1);  // the attacker
    const int d0 = b.routed(1010, 0);
    const int d1 = b.routed(1010, 0);
    const RuleTables t = b.tables();
    // 00498be0 searches from 1010 away from 1009: only 1011 is open. Two infantry (Stack 1) never pair.
    const DefenderSlotResolution r0 = resolveDefenderSlotOutcome(b.state, d0, 2, 1009, 1010, t, kBeginnerNoLog);
    REQUIRE(r0.morale.retreatHexId == 1011);
    REQUIRE(r0.morale.flight);
    CHECK(b.at(d0).hexId == 1012);  // fled one step on from its retreat hex
    const DefenderSlotResolution r1 = resolveDefenderSlotOutcome(b.state, d1, 2, 1009, 1010, t, kBeginnerNoLog);
    CHECK(r1.morale.retreatHexId == 1011);
    CHECK(b.at(d1).hexId == 1011);  // 00498000 steps back from D0's 1012 (no pair) to its own hex
    // Each flight's supply joins the slot's credit (counter 0): the found branch's 2, then the rest.
    CHECK(r0.morale.supplyCaptured == supplyCredit(400, 2) + supplyCredit(400, 4));
    CHECK(b.at(d0).supply == 0);
}

TEST_CASE("00498000(flee 1): a step whose Flee entry is 0 pays its Attack entry (4980fa..49810d)", "[stage44]") {
    FleeBoard b;
    b.types.header.push_back("ZOC");  // every type projects a ZOC (in formation 1)
    for (auto& row : b.types.rows) row.push_back("1");
    for (TerrFxRow& row : b.terrain.rows) row.attack = 1;  // TERRFX col 8
    const int u = b.add(1010, 0);
    // An enemy next to 1010 and 1011 but not 1012: the step 1010 -> 1011 is ZOC to ZOC below full MP,
    // so 00414e30 zeroes its Flee (41509e..41515d).
    int enemyHex = -1;
    for (const auto& [c, r] : hexNeighbors(10, 10)) {
        const int h = c * 100 + r;
        if (h != 1011 && hexDistance(h, 1011) == 1 && hexDistance(h, 1012) > 1) enemyHex = h;
    }
    REQUIRE(enemyHex >= 0);
    b.add(enemyHex, 1);
    const RuleTables t = b.tables();
    const int mp = unitFullMp(b.state.units[size_t(u)], t.unitTypes) - 1;
    const FleeStepCost first = fleeStepCost(b.state, u, 1010, 1011, mp, t, FleeMode::kRoutFlight);
    REQUIRE(first.flee == 0);
    REQUIRE(first.attack >= 1);
    const FleeStepCost second = fleeStepCost(b.state, u, 1011, 1012, mp - first.attack, t, FleeMode::kRoutFlight);
    REQUIRE(second.flee >= 1);
    REQUIRE(first.attack + second.flee <= mp);
    CHECK(fleeStopHex(b.state, u, std::vector<int>{1010, 1011, 1012}, mp, t) == 1012);
}

TEST_CASE("004975e0 uses Move for the withdrawal and keeps only its mode", "[withdrawal]") {
    FleeBoard b;
    const int u = b.add(1010, 0);
    b.supplyHex(1017, 0);
    b.state.units[u].mp = 5;
    b.state.units[u].fleeTargetHexId = 1007;
    SECTION("a new HQ leg takes priority over supply") {
        addCommandingHq(b.state, u, 1007, 1);
        CHECK(withdrawalMovePath(b.state, u, b.tables()) == std::vector<int>{1009, 1008});
        CHECK(b.state.units[u].fleeMode == 1);
    }
    SECTION("a distant supply target uses Move 1, not Flee 3, and the walk collapses the last MP") {
        CHECK(withdrawalMovePath(b.state, u, b.tables()) == std::vector<int>{1011, 1012, 1013, 1014});
        CHECK(b.state.units[u].fleeMode == 2);
    }
    SECTION("the collapsed stop and its predecessor both forbid stacking") {
        b.add(1014, 0);
        b.add(1013, 0);
        CHECK(withdrawalMovePath(b.state, u, b.tables()) == std::vector<int>{1011, 1012});
    }
    SECTION("a compatible friend still permits the collapsed stop") {
        const int artillery = b.add(1014, 0);
        b.state.units[artillery].unitTypeIdx = 4;  // Stack 2
        CHECK(withdrawalMovePath(b.state, u, b.tables()) == std::vector<int>{1011, 1012, 1013, 1014});
    }
    SECTION("no legal stop leaves the mover in place") {
        for (int id = 1011; id <= 1014; ++id) b.add(id, 0);
        CHECK(withdrawalMovePath(b.state, u, b.tables()).empty());
        const auto path = aiMovePath(b.state, u, 1017, b.tables());
        REQUIRE(path);
        CHECK(path->empty());  // valid stop in place, not Dig In
    }
    SECTION("a previous supply mode ignores a newly available HQ and chooses supply afresh") {
        addCommandingHq(b.state, u, 1007, 1);
        b.state.units[u].fleeMode = 2;
        b.supplyHex(1012, 0);
        CHECK(withdrawalMovePath(b.state, u, b.tables()) == std::vector<int>{1011, 1012});
        CHECK(b.state.units[u].fleeMode == 2);
    }
    SECTION("an existing HQ leg without its partner does not fall back to supply") {
        b.state.units[u].fleeMode = 1;
        CHECK(withdrawalMovePath(b.state, u, b.tables()).empty());
        CHECK(b.state.units[u].fleeMode == 1);
    }
    SECTION("no destination still initializes the persistent mode") {
        hexRef(b.map, 1017).list18 = {0, 0};
        CHECK(withdrawalMovePath(b.state, u, b.tables()).empty());
        CHECK(b.state.units[u].fleeMode == 2);
    }
    CHECK(b.state.units[u].fleeTargetHexId == 1007);
    CHECK(b.state.units[u].hexId == 1010);
    CHECK(b.state.units[u].mp == 5);
    CHECK(b.state.units[u].outcomeCode == kOutcomeActive);
}
