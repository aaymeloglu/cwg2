#include <catch2/catch_test_macros.hpp>

#include "rules/movement.h"
#include "rules/spotting.h"
#include "rules/turn.h"
#include "rules_test_util.h"

using namespace cwg2;

namespace {
struct Field {
    rules_test::CombatFixture fx{12, 12};
    BattleState state = rules_test::healthyCombatModel(fx, {{1, 0, 502, 9001, 501, 100},
                                                            {2, 1, 507, 9002, 501, 100}}).state;
    Field() {
        fx.unitTypes.header.insert(fx.unitTypes.header.end(), {"Spot Range", "ZOC"});
        for (auto& row : fx.unitTypes.rows) {
            row.push_back(row.front() == "9001" ? "3" : "1");
            row.push_back("1");
        }
        state.fogOfWar = true;
        state.currentSide = 0;
        state.units[1].formation = 1;
    }
    RuleTables tables() const { return {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx}; }
};
}  // namespace

TEST_CASE("Spotting uses each observer's inclusive range and halves it for a rout", "[spotting]") {
    Field f;
    auto& s = f.state;
    s.moveUnit(0, 504);
    refreshSpotting(s, f.tables());
    CHECK(s.units[1].spotted);
    CHECK_FALSE(s.units[0].spotted);
    CHECK(s.unitVisible(0));
    CHECK(s.unitVisible(1));
    s.units[0].outcomeCode = kOutcomeRouted;
    s.moveUnit(0, 505);
    refreshSpotting(s, f.tables());
    CHECK_FALSE(s.unitVisible(1));
    s.moveUnit(0, 506);
    refreshSpotting(s, f.tables());
    CHECK(s.unitVisible(1));
    s.units[0].men = 0;
    refreshSpotting(s, f.tables());
    CHECK_FALSE(s.unitVisible(1));
    s.fogOfWar = false;
    refreshSpotting(s, f.tables());
    CHECK(s.units[1].spotted);
}

TEST_CASE("Spotting optionally tests terrain and any observer suffices", "[spotting]") {
    Field f;
    auto& s = f.state;
    s.moveUnit(0, 504);
    f.fx.map.hexes[5 * 12 + 5].elevGrid = 20;
    refreshSpotting(s, f.tables());
    CHECK(s.unitVisible(1));
    s.lineOfSight = true;
    refreshSpotting(s, f.tables());
    CHECK_FALSE(s.unitVisible(1));
    BattleUnit scout = s.units[0];
    scout.hexId = 508;
    s.addUnit(scout);
    refreshSpotting(s, f.tables());
    CHECK(s.unitVisible(1));
}

TEST_CASE("A handover changes the hotseat viewer and keeps the human view on an AI turn", "[spotting]") {
    for (bool autoPlay : {false, true}) {
        Field f;
        auto& s = f.state;
        s.aiControlled[1] = autoPlay;
        refreshSpotting(s, f.tables());
        CHECK(s.unitVisible(0));
        CHECK_FALSE(s.unitVisible(1));
        TurnController::endHalf(s, f.tables(), true);
        REQUIRE(s.currentSide == 1);
        CHECK(s.units[0].spotted == autoPlay);
        CHECK(s.unitVisible(0) == autoPlay);
        CHECK(s.unitVisible(1) == !autoPlay);
        TurnController::endHalf(s, f.tables(), true);
        CHECK(s.unitVisible(0));
        CHECK_FALSE(s.unitVisible(1));
    }
}

TEST_CASE("The first sighting stops a move, charges just the walked prefix and commits Undo", "[spotting]") {
    Field f;
    auto& s = f.state;
    refreshSpotting(s, f.tables());
    CHECK_FALSE(enemyOccupied(s, 0, 507));
    CHECK_FALSE(isZocHex(s, 0, 506, f.fx.unitTypes, f.fx.map));
    s.units[0].mp = 7;  // a five-step order without the 1 MP collapse
    UndoStack undo;
    REQUIRE(executeMove(s, 0, 503, f.tables(), &undo).ok);
    REQUIRE_FALSE(undo.empty());
    // Only the step up to contact incurs fatigue, even though the target is four hexes away.
    for (auto& row : f.fx.terrFx.rows) {
        row.moveFatigue7 = 1;
        row.moveFatigue8 = 0;
    }
    struct Counter : Rng {
        int draws = 0;
        int roll(int, int) override { ++draws; return 11; }
    } rng;
    const int org = s.units[0].stat7;
    REQUIRE(executeMove(s, 0, 507, f.tables(), &undo, {1, 0, nullptr, &rng}).ok);
    CHECK(rng.draws == 1);
    CHECK(s.units[0].stat7 == org - 2);
    CHECK(s.units[0].hexId == 504);
    CHECK(s.units[0].mp == 5);
    CHECK(s.ownerAt(504) == 0);
    CHECK(s.ownerAt(505) != 0);
    CHECK(s.unitsAt(507) == std::vector<int>{1});
    CHECK(s.hasValidUnitIndex());
    CHECK(undo.empty());
    CHECK(enemyOccupied(s, 0, 507));
    CHECK(isZocHex(s, 0, 506, f.fx.unitTypes, f.fx.map));
    REQUIRE(executeMove(s, 0, 503, f.tables(), &undo).ok);
    CHECK(s.unitVisible(1));  // persists even outside the observer's range
    refreshSpotting(s, f.tables());
    CHECK_FALSE(s.unitVisible(1));
}

TEST_CASE("An enemy walking through sight is revealed only on its visible steps", "[spotting]") {
    Field f;
    auto& s = f.state;
    s.aiControlled[1] = true;
    s.currentSide = 1;
    refreshSpotting(s, f.tables());
    CHECK_FALSE(s.unitVisible(1));
    CHECK_FALSE(spotOnStep(s, 1, 505, f.tables(), false));
    CHECK(s.unitVisible(1));
    CHECK_FALSE(spotOnStep(s, 1, 506, f.tables(), true));
    CHECK(s.unitVisible(1));  // retreat keeps the mark
    CHECK_FALSE(spotOnStep(s, 1, 506, f.tables(), false));
    CHECK_FALSE(s.unitVisible(1));
}
