#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <functional>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "gamedata/game_set.h"
#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/rng.h"
#include "rules_test_util.h"

using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnitWithStats;

TEST_CASE("buildBattleState copies placed units only, raw .UDT order") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1000, /*side=*/0, /*hexId=*/101, /*arrivalTurn=*/0, /*men=*/50, /*origMen=*/50),
        makeUnitWithStats(/*id=*/1001, /*side=*/0, /*hexId=*/99999, /*arrivalTurn=*/0, 40, 40),  // off-board
        makeUnitWithStats(/*id=*/2000, /*side=*/1, /*hexId=*/303, /*arrivalTurn=*/0, 60, 60),
        makeUnitWithStats(/*id=*/2001, /*side=*/1, /*hexId=*/404, /*arrivalTurn=*/3, 70, 70),  // reinforcement
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);            // placed only
    REQUIRE(st.pendingReinforcements.size() == 1);
    REQUIRE(st.currentSide == 0);             // Confederate opens (orders.md §5a)
    REQUIRE(st.turn == 1);

    CHECK(st.units[0].rosterIndex == 0);
    CHECK(st.units[1].rosterIndex == 2);
    CHECK(st.pendingReinforcements[0].rosterIndex == 3);
}

TEST_CASE("BattleUnit fields map the pinned roster columns") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1000, /*side=*/1, /*hexId=*/512, /*arrivalTurn=*/0, /*men=*/123,
                /*origMen=*/456, /*stat7=*/11, /*stat8=*/22, /*stat9=*/33, /*stat10=*/77,
                /*stat11=*/88, /*supply=*/9, /*dugIn=*/true, /*movePoints=*/14),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 1);
    const BattleUnit& u = st.units[0];
    CHECK(u.side == 1);
    CHECK(u.hexId == 512);
    CHECK(u.men == 123);
    CHECK(u.origMen == 456);
    CHECK(u.stat7 == 11);
    CHECK(u.stat8 == 22);
    CHECK(u.stat9 == 33);
    CHECK(u.stat10 == 77);
    CHECK(u.stat11 == 88);
    CHECK(u.supply == 9);       // .UDT col 14 -> roster +0x9c
    CHECK(u.mp == 14);          // .UDT col 15 -> roster +0xa0
    CHECK(u.dugIn == true);     // raw field 26 -> roster +0xd0 (TENTATIVE, map_renderer.cpp precedent)
    CHECK(u.formation == 0);
    CHECK(u.fleeing == false);  // BOUNDED DEAD END, always false at build
    CHECK(u.fired == false);    // always false at build (pre half-start-reset postcondition)
}

TEST_CASE("buildBattleState seeds formation from the pinned .UDT column (field 18, roster +0xb0)") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1000, 0, /*hexId=*/101, 0, 50, 50, 10, 20, 30, 60, 65, 8,
                          /*dugIn=*/false, /*movePoints=*/18, /*formation=*/1),
        makeUnitWithStats(/*id=*/1001, 0, /*hexId=*/202, 0, 50, 50, 10, 20, 30, 60, 65, 8,
                          /*dugIn=*/false, /*movePoints=*/18, /*formation=*/0),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);
    CHECK(st.units[0].formation == 1);  // [RE roster.h: field 18 == 1]
    CHECK(st.units[1].formation == 0);  // [RE roster.h: field 18 == 0]
}

TEST_CASE("buildBattleState seeds moralePool from Scenario::morale[0..1] in [Confederate, Union] "
          "order -- Stage 10 Task 7/8 pin (battle_state.h's own moralePool citation), mirrors "
          "supplyPool's own seed shape exactly") {
    ScenarioSet set = makeSet({makeUnitWithStats(/*id=*/1000, /*side=*/0, /*hexId=*/101, /*arrivalTurn=*/0,
                                                 /*men=*/50, /*origMen=*/50)});
    set.info.morale = {800, 500};
    BattleState st = buildBattleState(set);
    CHECK(st.moralePool == std::array<int, 2>{800, 500});
}

TEST_CASE("buildBattleState leaves moralePool at 0/0 when Scenario::morale is missing or short -- "
          "disclosed, not fabricated (Task 7's own corpus check: never fires on real .SCF content, "
          "all 213 shipped files carry morale= with exactly 2 fields)") {
    ScenarioSet emptySet = makeSet({makeUnitWithStats(1000, 0, 101, 0, 50, 50)});
    REQUIRE(emptySet.info.morale.empty());  // [INV] makeSet's own default -- no morale key set
    CHECK(buildBattleState(emptySet).moralePool == std::array<int, 2>{0, 0});

    ScenarioSet shortSet = makeSet({makeUnitWithStats(1000, 0, 101, 0, 50, 50)});
    shortSet.info.morale = {900};  // only one field -- the "short" case
    CHECK(buildBattleState(shortSet).moralePool == std::array<int, 2>{0, 0});
}

TEST_CASE("stacking cap: third unit in a hex is rejected at build") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),  // third unit, same hex -- 00405ff0's cap
    });
    REQUIRE_THROWS_AS(buildBattleState(set), std::runtime_error);
}

TEST_CASE("unitsAt returns roster-order-stable indices into units, matching Placement's contract") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 3);
    CHECK(st.unitsAt(707) == std::vector<int>{0, 2});
    CHECK(st.unitsAt(808) == std::vector<int>{1});
    CHECK(st.unitsAt(99999).empty());  // never null, per Placement's own contract
}

TEST_CASE("fixed-roll Rng override forces the pinned value") {
    FixedRng rng(100);  // the g_fixed_random hook
    REQUIRE(rng.roll(0, 32767) == 100);
}

TEST_CASE("StdRng stays within the requested inclusive range") {
    StdRng rng(12345);
    for (int i = 0; i < 200; ++i) {
        const int v = rng.roll(3, 9);
        CHECK(v >= 3);
        CHECK(v <= 9);
    }
}

TEST_CASE("StdRng::serializeState/deserializeState round-trip: a fresh, "
          "differently-seeded engine reproduces the serialized engine's "
          "exact next 100 rolls") {
    StdRng source(777);
    for (int i = 0; i < 37; ++i) source.roll(0, 32767);  // advance the stream some
    const std::string state = source.serializeState();

    std::vector<int> expected;
    for (int i = 0; i < 100; ++i) expected.push_back(source.roll(1, 6000));

    StdRng restored(999999);  // deliberately a DIFFERENT seed than source's
    REQUIRE(restored.deserializeState(state));
    std::vector<int> actual;
    for (int i = 0; i < 100; ++i) actual.push_back(restored.roll(1, 6000));

    CHECK(actual == expected);
}

TEST_CASE("StdRng::deserializeState on garbage text fails and leaves the "
          "engine unchanged") {
    StdRng rng(42);
    for (int i = 0; i < 10; ++i) rng.roll(0, 100);
    const std::string before = [&] {
        StdRng probe(42);
        for (int i = 0; i < 10; ++i) probe.roll(0, 100);
        return probe.serializeState();
    }();
    CHECK(rng.serializeState() == before);

    REQUIRE_FALSE(rng.deserializeState("not a valid mt19937 state at all"));
    CHECK(rng.serializeState() == before);  // untouched by the failed parse
}

TEST_CASE("rebuildUnitIndex reconstructs occupancy of live units, "
          "matching a from-scratch buildBattleState equivalent") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),
    });
    const BattleState reference = buildBattleState(set);  // the ground truth

    BattleState scrambled;
    scrambled.units = reference.units;
    REQUIRE(scrambled.unitsAt(707).empty());  // stale before the rebuild

    scrambled.rebuildUnitIndex();

    CHECK(scrambled.unitsAt(707) == reference.unitsAt(707));
    CHECK(scrambled.unitsAt(808) == reference.unitsAt(808));
    CHECK(scrambled.unitsAt(99999).empty());

    scrambled.moveUnit(0, 909);
    CHECK(scrambled.unitsAt(707) == std::vector<int>{2});
    CHECK(scrambled.unitsAt(909) == std::vector<int>{0});
}

TEST_CASE("applyHexOrder restores a movement-formed (non-ascending) stack's lived "
          "order; multiOccupantHexOrders captures exactly the multi-occupant hexes") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/909, 0, 50, 50),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 3);
    st.moveUnit(0, 909);  // slot 0 (built at 707) arrives at 909 AFTER slot 2 was already there
    REQUIRE(st.unitsAt(909) == std::vector<int>{2, 0});  // lived order: 2 first, 0 second -- non-ascending

    const auto orders = st.multiOccupantHexOrders();
    REQUIRE(orders.size() == 1);
    CHECK(orders[0].first == 909);
    CHECK(orders[0].second == std::vector<int>{2, 0});

    st.rebuildUnitIndex();  // the load path's own membership-only rebuild -- LOSES the lived order
    REQUIRE(st.unitsAt(909) == std::vector<int>{0, 2});  // now ascending, NOT the lived order anymore

    REQUIRE(st.applyHexOrder(909, orders[0].second));  // restore the lived order
    CHECK(st.unitsAt(909) == std::vector<int>{2, 0});  // back to non-ascending -- the mutation tooth
}

TEST_CASE("applyHexOrder rejects a non-permutation and leaves the hex untouched [INV]") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/707, 0, 50, 50),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.unitsAt(707) == std::vector<int>{0, 1});

    CHECK_FALSE(st.applyHexOrder(707, {0}));         // missing an occupant
    CHECK_FALSE(st.applyHexOrder(707, {0, 1, 5}));   // extra/unknown index
    CHECK_FALSE(st.applyHexOrder(707, {0, 0}));      // duplicate, not a real permutation
    CHECK(st.unitsAt(707) == std::vector<int>{0, 1});  // untouched by every rejected call

    CHECK(st.applyHexOrder(707, {1, 0}));  // a genuine permutation IS accepted
    CHECK(st.unitsAt(707) == std::vector<int>{1, 0});
}

TEST_CASE("BattleModel's restore constructor splices a BattleState in place of "
          "buildBattleState AND leaves unitsAt() consistent") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),
    });
    BattleState restored = buildBattleState(set);
    restored.turn = 9;
    restored.currentSide = 1;
    BattleState bulkRestored;
    bulkRestored.turn = restored.turn;
    bulkRestored.currentSide = restored.currentSide;
    bulkRestored.units = restored.units;

    REQUIRE_THROWS_AS(BattleModel(set, bulkRestored), std::runtime_error);
    bulkRestored.rebuildUnitIndex();
    BattleModel m(set, std::move(bulkRestored));

    CHECK(m.state.turn == 9);
    CHECK(m.state.currentSide == 1);
    CHECK(m.state.unitsAt(707) == restored.unitsAt(707));
    CHECK(m.state.unitsAt(808) == restored.unitsAt(808));
}

TEST_CASE("BattleModel restoration preserves stack order without rebuilding") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, 101, 0, 50, 50),
        makeUnitWithStats(1001, 0, 202, 0, 50, 50),
        makeUnitWithStats(1002, 0, 303, 0, 50, 50),
    });
    BattleState state = buildBattleState(set);
    state.moveUnit(0, 303);
    const BattleModel model(set, state);
    CHECK(model.state == state);
    CHECK(model.state.unitsAt(303) == std::vector<int>{2, 0});
}

TEST_CASE("full state equality observes future-gameplay fields and ignores vacated hex history") {
    BattleState base = buildBattleState(makeSet({
        makeUnitWithStats(1000, 0, 101, 0, 50, 50),
        makeUnitWithStats(1001, 0, 101, 0, 50, 50),
        makeUnitWithStats(1002, 1, 202, 3, 50, 50),
    }));
    base.leaders.emplace_back();
    const std::vector<std::function<void(BattleState&)>> changes = {
        [](auto& s) { ++s.units[0].stat7; },
        [](auto& s) { ++s.units[0].stat8; },
        [](auto& s) { ++s.units[0].stat9; },
        [](auto& s) { ++s.units[0].stat10; },
        [](auto& s) { ++s.units[0].stat11; },
        [](auto& s) { --s.units[0].mp; },
        [](auto& s) { s.units[0].attackedFromDir[2] = true; },
        [](auto& s) { s.units[0].outcomeCode = 2; },
        [](auto& s) { ++s.units[0].historyStat; },
        [](auto& s) { ++s.pendingReinforcements[0].arrivalTurn; },
        [](auto& s) { ++s.leaders[0].u7; },
        [](auto& s) { s.vpOwner[101] = 1; },
        [](auto& s) { s.applyHexOrder(101, {1, 0}); },
        [](auto& s) { s.evictUnit(0); }, // detects stale/missing membership too
    };
    for (size_t i = 0; i < changes.size(); ++i) {
        INFO("state difference " << i);
        BattleState changed = base;
        changes[i](changed);
        CHECK(changed != base);
    }
    BattleState moved = base;
    moved.moveUnit(1, 303);
    moved.moveUnit(1, 101);
    CHECK(moved == base);
    CHECK(moved.hasValidUnitIndex());
}

TEST_CASE("occupancy rebuild excludes destroyed, off-board and pending units") {
    BattleState state;
    BattleUnit live;
    live.men = 50;
    live.hexId = 505;
    state.addUnit(live);
    state.addUnit(live);
    state.units[0].men = 0;
    state.evictUnit(0);
    BattleUnit offBoard = live;
    offBoard.hexId = 99999;
    state.addUnit(offBoard);
    BattleUnit pending = live;
    pending.arrivalTurn = 2;
    state.pendingReinforcements.push_back(pending);
    REQUIRE(state.unitsAt(505) == std::vector<int>{1});
    REQUIRE(state.hasValidUnitIndex());
    const BattleState before = state;
    state.rebuildUnitIndex();
    CHECK(state == before);
    state.moveUnit(0, 606); // a destroyed slot cannot re-enter occupancy
    CHECK(state.unitsAt(606).empty());
    CHECK(state.hasValidUnitIndex());
}
