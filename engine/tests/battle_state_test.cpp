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

using namespace cwg2;

namespace {

SpreadTable idOnlyTable() {
    SpreadTable t;
    t.header = {"ID"};
    return t;
}

// A raw .UDT row wide enough (35 cols) to carry the stat9/10/11/supply/dugIn
// fields buildBattleState reads directly from UnitRecord::raw (roster.h only
// promotes cols 0-8/12/13/15/19-21 to typed columns). Columns not passed in
// stay "0" -- battle_state.cpp's rawIntAt degrades a short/blank/missing
// field to 0, the same tolerance battle/map_renderer.cpp's identical helper
// applies for synthetic fixtures narrower than the real 35-wide corpus.
std::vector<std::string> makeRaw(int stat9, int stat10, int stat11, int supply, bool dugIn) {
    std::vector<std::string> raw(35, "0");
    raw[9] = std::to_string(stat9);
    raw[10] = std::to_string(stat10);
    raw[11] = std::to_string(stat11);
    raw[14] = std::to_string(supply);
    raw[26] = dugIn ? "1" : "0";
    return raw;
}

UnitRecord makeUnit(int id, int side, int hexId, int arrivalTurn, int men, int origMen,
                    int stat7 = 10, int stat8 = 20, int stat9 = 30, int stat10 = 60, int stat11 = 65,
                    int supply = 8, bool dugIn = false, int movePoints = 18) {
    UnitRecord u;
    u.id = id;
    u.side = side;
    u.hexId = hexId;
    u.arrivalTurn = arrivalTurn;
    u.movePoints = movePoints;
    u.men = men;
    u.origMen = origMen;
    u.u7 = stat7;
    u.u8 = stat8;
    u.raw = makeRaw(stat9, stat10, stat11, supply, dugIn);
    return u;
}

ScenarioSet makeSet(const std::vector<UnitRecord>& units) {
    ScenarioSet set;
    set.roster = resolveRoster(units, {}, {}, idOnlyTable(), idOnlyTable());
    return set;
}

}  // namespace

TEST_CASE("buildBattleState copies placed units only, raw .UDT order") {
    ScenarioSet set = makeSet({
        makeUnit(/*id=*/1000, /*side=*/0, /*hexId=*/101, /*arrivalTurn=*/0, /*men=*/50, /*origMen=*/50),
        makeUnit(/*id=*/1001, /*side=*/0, /*hexId=*/99999, /*arrivalTurn=*/0, 40, 40),  // off-board
        makeUnit(/*id=*/2000, /*side=*/1, /*hexId=*/303, /*arrivalTurn=*/0, 60, 60),
        makeUnit(/*id=*/2001, /*side=*/1, /*hexId=*/404, /*arrivalTurn=*/3, 70, 70),  // reinforcement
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
        makeUnit(/*id=*/1000, /*side=*/1, /*hexId=*/512, /*arrivalTurn=*/0, /*men=*/123,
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
    CHECK(u.formation == 0);    // no .UDT source pinned; defaults to line/dismounted
    CHECK(u.fleeing == false);  // BOUNDED DEAD END, always false at build
    CHECK(u.fired == false);    // always false at build (pre half-start-reset postcondition)
}

TEST_CASE("stacking cap: third unit in a hex is rejected at build") {
    ScenarioSet set = makeSet({
        makeUnit(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnit(1001, 0, /*hexId=*/707, 0, 50, 50),
        makeUnit(1002, 0, /*hexId=*/707, 0, 50, 50),  // third unit, same hex -- 00405ff0's cap
    });
    REQUIRE_THROWS_AS(buildBattleState(set), std::runtime_error);
}

TEST_CASE("unitsAt returns roster-order-stable indices into units, matching Placement's contract") {
    ScenarioSet set = makeSet({
        makeUnit(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnit(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnit(1002, 0, /*hexId=*/707, 0, 50, 50),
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
