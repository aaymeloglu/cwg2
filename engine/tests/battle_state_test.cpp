// Tests for rules/battle_state.h (Stage 6 Task 5): BattleUnit/BattleState and
// buildBattleState, the mutable per-battle authority built once from an
// immutable ScenarioSet. Field values below are synthetic-but-distinct so
// each assertion can tell which roster column landed in which BattleUnit
// field; the roster<->BattleUnit column mapping itself is combat.md's
// "Dyntrace 2026-07-11" roster live-field map (battle_state.h/.cpp carry the
// same evidence per-field).
#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <vector>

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

    // Roster file order preserved among the placed units (the dyntrace
    // lesson: roster index != id-1000, so rosterIndex is the only stable
    // back-reference).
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
    // .UDT cols 7/8/9/10/11 -> roster +0x74/+0x78/+0x7c/+0x84/+0x88
    // (combat.md "Dyntrace 2026-07-11").
    CHECK(u.stat7 == 11);
    CHECK(u.stat8 == 22);
    CHECK(u.stat9 == 33);
    CHECK(u.stat10 == 77);
    CHECK(u.stat11 == 88);
    CHECK(u.supply == 9);       // .UDT col 14 -> roster +0x9c
    CHECK(u.mp == 14);          // .UDT col 15 -> roster +0xa0
    CHECK(u.dugIn == true);     // raw field 26 -> roster +0xd0 (TENTATIVE, map_renderer.cpp precedent)
    // .UDT col 18 -> roster +0xb0 (udt.md field 18, pinned Stage 7 Task 2).
    // This fixture's makeUnitWithStats defaults formation=0 (not passed here).
    CHECK(u.formation == 0);
    CHECK(u.fleeing == false);  // BOUNDED DEAD END, always false at build
    CHECK(u.fired == false);    // always false at build (pre half-start-reset postcondition)
}

TEST_CASE("buildBattleState seeds formation from the pinned .UDT column (field 18, roster +0xb0)") {
    // Stage 7 Task 2: corpus-diff of BULL1's dyntrace +0xb0 vector against
    // every .UDT column found field 18 matching 43/43 exact; the loader's
    // own field-18 case (00405ff0, case 0x12 -> piVar6[8] == record+0xb0)
    // independently confirms the same offset (roster.h's UnitRecord::formation
    // citation). This replaces the old formation-0-always default this test
    // file's own prior version documented as unsourced.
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
